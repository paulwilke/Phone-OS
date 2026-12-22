#include "WebApi.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <set>

#include "../app/SafePath.h"
#include "../app/Toml.h"
#include "../app/WifiController.h"
#include "../config/ConfigLoader.h"
#include "../config/Diagnostic.h"
#include "../config/schema_generated.h"
#include "Json.h"
#include "Zip.h"

namespace {

bool isMethod(const http::Request& r, const char* m) { return strcmp(r.method, m) == 0; }

const char* simText(SimStatus s) {
  switch (s) {
    case SimStatus::Ready:       return "ready";
    case SimStatus::Missing:     return "missing";
    case SimStatus::PinRequired: return "pin_required";
    case SimStatus::PinWrong:    return "pin_wrong";
    case SimStatus::PukRequired: return "puk_required";
    default:                     return "unknown";
  }
}

const char* wifiPhaseText(WifiPhase p) {
  switch (p) {
    case WifiPhase::Connecting:  return "connecting";
    case WifiPhase::Connected:   return "station";
    case WifiPhase::AccessPoint: return "access_point";
    case WifiPhase::Failed:      return "failed";
    default:                     return "off";
  }
}

int hexDigit(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

// URL-decode `name=value` from a query string. A percent sign takes exactly two hex digits (strtol took
// "% 1", "%+1" and "%-1" as well); anything else is not a value.
bool queryValue(const char* query, const char* name, char* out, size_t size) {
  const size_t n = strlen(name);
  const char* p = query;
  while (*p) {
    if (strncmp(p, name, n) == 0 && p[n] == '=') {
      p += n + 1;
      size_t o = 0;
      while (*p && *p != '&') {
        char c = *p++;
        if (c == '+') {
          c = ' ';
        } else if (c == '%') {
          const int hi = hexDigit(p[0]), lo = p[0] ? hexDigit(p[1]) : -1;
          if (hi < 0 || lo < 0) return false;
          c = (char)(hi * 16 + lo);
          p += 2;
        }
        if (o + 1 >= size) return false;
        out[o++] = c;
      }
      out[o] = '\0';
      return true;
    }
    while (*p && *p != '&') ++p;
    if (*p == '&') ++p;
  }
  return false;
}

// A minimal in-memory store that exposes a single file. Used for validation.
class OneFileStore : public ConfigStore {
public:
  std::string path, data;

  bool read(const std::string& p, std::string& out, size_t maxBytes) override {
    if (p != path) { out.clear(); return false; }
    out = data.size() <= maxBytes ? data : data.substr(0, maxBytes);
    return true;
  }
  bool readTail(const std::string& p, std::string& out, size_t maxBytes) override {
    if (p != path) { out.clear(); return false; }
    out = data.size() <= maxBytes ? data : data.substr(data.size() - maxBytes);
    return true;
  }
  bool readAt(const std::string& p, uint64_t offset, std::string& out, size_t maxBytes) override {
    out.clear();
    if (p != path) return false;
    if (offset < data.size()) out = data.substr((size_t)offset, maxBytes);
    return true;
  }
  int64_t fileSize(const std::string& p) override {
    return p == path ? (int64_t)data.size() : -1;
  }
  bool write(const std::string&, std::string_view) override { return false; }
  bool remove(const std::string&) override { return false; }
  bool list(const std::string&, std::vector<FileEntry>&) override { return false; }
};

std::string formatDiagnostic(const config::Diagnostic& d) {
  std::string msg = config::diagnosticName(d.code);
  for (const auto& arg : d.args) {
    msg += ": ";
    msg += arg;
  }
  return msg;
}

// Append a JSON-escaped string to buf[pos], returning false when it does not fit.
bool appendJsonStr(char* buf, size_t cap, size_t& pos, const std::string& s) {
  auto put = [&](char c) -> bool {
    if (pos + 1 >= cap) return false;
    buf[pos++] = c;
    return true;
  };
  if (!put('"')) return false;
  for (unsigned char c : s) {
    if (c == '"')       { if (!put('\\') || !put('"'))  return false; }
    else if (c == '\\') { if (!put('\\') || !put('\\')) return false; }
    else if (c == '\n') { if (!put('\\') || !put('n'))  return false; }
    else if (c == '\r') { if (!put('\\') || !put('r'))  return false; }
    else if (c == '\t') { if (!put('\\') || !put('t'))  return false; }
    else if (c < 0x20) {
      char esc[8];
      snprintf(esc, sizeof(esc), "\\u%04x", c);
      for (const char* q = esc; *q; ++q) if (!put(*q)) return false;
    } else {
      if (!put((char)c)) return false;
    }
  }
  return put('"');
}

}  // namespace

WebApi::WebApi(ConfigStore& store, WebAssets& assets, WebHost& host, AppCore& app, i18n::Translator& translator)
    : store_(store), assets_(assets), host_(host), app_(app), translator_(translator) {}

// ---------------------------------------------------------------------------
// Response helpers
// ---------------------------------------------------------------------------

void WebApi::jsonResp(http::Response& res, int status, const char* body) {
  res.status = status;
  res.contentType = "application/json; charset=utf-8";
  res.body = body;
  res.length = strlen(body);
}

void WebApi::jsonError(http::Response& res, int status, const char* message) {
  // {"error":"..."}
  size_t n = 0;
  resp_[n++] = '{';
  resp_[n++] = '"'; resp_[n++] = 'e'; resp_[n++] = 'r'; resp_[n++] = 'r';
  resp_[n++] = 'o'; resp_[n++] = 'r'; resp_[n++] = '"'; resp_[n++] = ':';
  appendJsonStr(resp_, sizeof(resp_), n, message);
  resp_[n++] = '}';
  resp_[n] = '\0';
  jsonResp(res, status, resp_);
}

void WebApi::error(int status, http::Response& res) {
  jsonError(res, status, http::reasonPhrase(status));
}

void WebApi::ok(http::Response& res, const char* warnings) {
  size_t n = 0;
  const auto put = [&](const char* s) { while (*s && n + 1 < sizeof(resp_)) resp_[n++] = *s++; };
  put("{\"ok\":true,\"restart_required\":true");
  if (warnings && *warnings) {
    put(",\"warnings\":");
    appendJsonStr(resp_, sizeof(resp_), n, warnings);
  }
  put("}");
  resp_[n] = '\0';
  jsonResp(res, 200, resp_);
}

// ---------------------------------------------------------------------------
// Authentication
// ---------------------------------------------------------------------------

bool WebApi::webPassword(char* out, size_t size) {
  out[0] = '\0';
  std::string text;
  if (!store_.read(kSecretsPath, text, kMaxConfigFile)) return false;
  if (text.empty()) return false;

  OneFileStore vs;
  vs.path = kSecretsPath;
  vs.data = text;
  config::ConfigLoader loader(vs);
  const auto result = loader.load();
  // Zero the secrets from memory.
  std::fill(text.begin(), text.end(), '\0');

  // A password that does not fit the buffer is not compared by its first bytes: the API stays locked and says why.
  if (result.webPassword.size() >= size) return false;
  snprintf(out, size, "%s", result.webPassword.c_str());
  return strlen(out) >= kMinWebPassword;
}

// Returns false when authentication fails; the response is already set then.
bool WebApi::authenticate(const http::Request& req, http::Response& res, uint32_t now) {
  char expected[kMaxWebPassword + 1];
  if (!webPassword(expected, sizeof(expected))) {
    memset(expected, 0, sizeof(expected));
    jsonError(res, 403,
      "No usable web password: enter web_password (4 to 100 characters) in /config/secrets.toml "
      "(scripts/deviceconfig.py write secrets.toml ...)");
    return false;
  }

  if (locked_) {
    if ((int32_t)(now - lockedUntil_) < 0) {
      memset(expected, 0, sizeof(expected));
      jsonError(res, 429, "Too many failed attempts, wait one minute");
      return false;
    }
    locked_ = false;
    failures_ = 0;
  }

  char given[kMaxWebPassword + 1];
  const bool parsed = http::basicPassword(req.authorization, given, sizeof(given));
  const bool good = parsed && http::constantTimeEquals(given, expected);
  memset(expected, 0, sizeof(expected));
  memset(given, 0, sizeof(given));

  if (!good) {
    if (++failures_ >= kMaxFailures) {
      locked_ = true;
      lockedUntil_ = now + kLockSeconds;
    }
    jsonError(res, 401, "Wrong password");
    return false;
  }
  failures_ = 0;
  return true;
}

// ---------------------------------------------------------------------------
// Dispatch
// ---------------------------------------------------------------------------

void WebApi::handle(const http::Request& req, http::Response& res, uint32_t now) {
  const bool get = isMethod(req, "GET");

  // The page itself needs no password — it is the login form.
  if (strcmp(req.path, "/") == 0 || strcmp(req.path, "/index.html") == 0) {
    if (!get) return jsonError(res, 405, "GET only");
    size_t len = 0;
    const char* page = assets_.indexHtml(len);
    res.status = 200;
    res.contentType = "text/html; charset=utf-8";
    res.body = page;
    res.length = len;
    return;
  }

  if (strncmp(req.path, "/api/", 5) != 0) return jsonError(res, 404, "Not found");

  // Authenticate before revealing whether a route exists.
  if (!authenticate(req, res, now)) return;
  // Somebody who knows the password is using the page: Wi-Fi stays on for the idle time from now.
  if (WifiController* wifi = app_.wifiController()) wifi->noteActivity(now);

  if (!get && strcmp(req.custom, "1") != 0)
    return jsonError(res, 403, "Header X-Phone-OS: 1 missing");

  const char* p = req.path + 4;  // "/..."

  if (get) {
    if (strcmp(p, "/state")    == 0) return state(res, now);
    if (strcmp(p, "/settings") == 0) return getConfigJson(kSettingsPath, res);
    if (strcmp(p, "/contacts") == 0) return getConfigJson(kContactsPath, res);
    if (strcmp(p, "/secrets")  == 0) return getConfigJson(kSecretsPath,  res);
    if (strcmp(p, "/files")    == 0) return listFiles(req, res);
    if (strcmp(p, "/file")     == 0) return getFile(req, res);
    if (strcmp(p, "/backup")   == 0) return backup(res);
    if (strcmp(p, "/languages") == 0) return languages(res);
    if (strcmp(p, "/books")    == 0) return listBooks(res);
    if (strncmp(p, "/lang/", 6) == 0) {
      // "/lang/<code>", "/lang/<code>/labels" and "/lang/<code>/help?tab=<id>": the words, the labels, and the
      // help texts of one tab (see langCatalog).
      const std::string rest(p + 6);
      for (const auto& part : {std::make_pair(std::string("/labels"), CatalogPart::Labels),
                               std::make_pair(std::string("/help"), CatalogPart::Help)}) {
        const std::string& suffix = part.first;
        if (rest.size() > suffix.size() && rest.compare(rest.size() - suffix.size(), suffix.size(), suffix) == 0) {
          char tab[kTabIdMax] = "";
          if (part.second == CatalogPart::Help && !queryValue(req.query, "tab", tab, sizeof(tab)))
            return jsonError(res, 400, "tab= missing or too long");
          return langCatalog(rest.substr(0, rest.size() - suffix.size()).c_str(), res, part.second, tab);
        }
      }
      return langCatalog(rest.c_str(), res, CatalogPart::Words, "");
    }
  } else if (isMethod(req, "PUT") || isMethod(req, "POST")) {
    if (strcmp(p, "/settings") == 0) return putConfigJson(kSettingsPath, req, res);
    if (strcmp(p, "/contacts") == 0) return putConfigJson(kContactsPath, req, res);
    if (strcmp(p, "/secrets")  == 0) return putConfigJson(kSecretsPath,  req, res);
    if (strcmp(p, "/file")     == 0) return putFile(req, res);
    if (strcmp(p, "/restore")  == 0) return restore(req, res);
    if (strcmp(p, "/books/start")  == 0) return startBook(req, res);
    if (strcmp(p, "/books/part")   == 0) return bookPart(req, res);
    if (strcmp(p, "/books/delete") == 0) return deleteBook(req, res);
    if (strcmp(p, "/restart")  == 0) {
      app_.log("WEB: restart requested");
      host_.requestRestart();
      jsonResp(res, 200, "{\"ok\":true}");
      return;
    }
    if (strcmp(p, "/wifi-extend") == 0) {
      // The activity above has restarted the idle time already; the button is there to say so on purpose.
      app_.log("WEB: Wi-Fi kept on");
      const WifiController* wifi = app_.wifiController();
      // The body is not copied: it must live in the object, like every other answer.
      snprintf(resp_, sizeof(resp_), "{\"ok\":true,\"seconds_left\":%u}", wifi ? static_cast<unsigned>(wifi->secondsLeft(now)) : 0u);
      jsonResp(res, 200, resp_);
      return;
    }
    if (strcmp(p, "/wifi-off") == 0) {
      host_.requestWifiOff();
      jsonResp(res, 200, "{\"ok\":true}");
      return;
    }
  } else if (isMethod(req, "DELETE")) {
    if (strcmp(p, "/file") == 0) return deleteFile(req, res);
  }
  jsonError(res, 404, "Not found");
}

// ---------------------------------------------------------------------------
// State
// ---------------------------------------------------------------------------

void WebApi::state(http::Response& res, uint32_t now) {
  // Read the password-and-secrets presence without logging content.
  bool pinSet = false, pwSet = false;
  {
    std::string text;
    if (store_.read(kSecretsPath, text, kMaxConfigFile)) {
      OneFileStore vs;
      vs.path = kSecretsPath; vs.data = text;
      config::ConfigLoader loader(vs);
      const auto r = loader.load();
      pinSet = !r.simPin.empty();
      pwSet  = r.webPassword.size() >= kMinWebPassword;
      std::fill(text.begin(), text.end(), '\0');
    }
  }

  const AppCore::State s = app_.state();
  WifiController* wifi = app_.wifiController();
  const WifiPhase wp = wifi ? wifi->phase() : WifiPhase::Off;

  size_t n = 0;
  auto puts = [&](const char* str) { while (*str && n + 1 < sizeof(resp_)) resp_[n++] = *str++; };
  auto putInt = [&](int64_t v) {
    char tmp[24]; snprintf(tmp, sizeof(tmp), "%lld", (long long)v); puts(tmp);
  };
  auto putBool = [&](bool v) { puts(v ? "true" : "false"); };

  puts("{\"firmware\":");    appendJsonStr(resp_, sizeof(resp_), n, app_.firmware());
  puts(",\"child\":");       appendJsonStr(resp_, sizeof(resp_), n, app_.profile().childName);
  puts(",\"battery_percent\":"); putInt(s.batteryPercent);
  puts(",\"sim\":");         appendJsonStr(resp_, sizeof(resp_), n, simText(s.sim));
  puts(",\"voice\":");       putBool(s.voice == VoiceStatus::Ready);
  puts(",\"epoch\":");       putInt(app_.epochUtc());
  puts(",\"tz_offset_minutes\":"); putInt(app_.tzOffsetMinutes());
  // The page shows itself in this language until the parent chooses another one.
  puts(",\"language\":");  appendJsonStr(resp_, sizeof(resp_), n, app_.profile().interfaceLanguage);
  puts(",\"wifi\":{\"state\":");
  appendJsonStr(resp_, sizeof(resp_), n, wifiPhaseText(wp));
  puts(",\"ssid\":"); appendJsonStr(resp_, sizeof(resp_), n, wifi ? wifi->ssid() : std::string());
  puts(",\"address\":"); appendJsonStr(resp_, sizeof(resp_), n, wifi ? wifi->address() : std::string());
  puts(",\"seconds_left\":"); putInt(wifi ? wifi->secondsLeft(now) : 0);
  puts("}");
  puts(",\"set\":{\"pin\":"); putBool(pinSet);
  puts(",\"web_password\":"); putBool(pwSet);
  puts("}}");
  // A buffer that ran full holds cut JSON, which the page cannot read: say so instead (a child's name is
  // bounded by the loader, so this is a guard, not an expected answer).
  if (n + 1 >= sizeof(resp_)) return jsonError(res, 500, "Response too large");
  resp_[n] = '\0';

  jsonResp(res, 200, resp_);
}

// ---------------------------------------------------------------------------
// Config files as JSON
// ---------------------------------------------------------------------------

void WebApi::getConfigJson(const char* path, http::Response& res) {
  std::string text;
  // The page saves a tab into what this answers: "{}" for a file the card only refused would have the save
  // replace the whole file with that one tab (issue 113). So only a file the card does not list is "{}".
  const config::ConfigLoader::FileRead got = config::ConfigLoader::readFile(store_, path, text, kMaxConfigFile + 1);
  if (got == config::ConfigLoader::FileRead::Unreadable) return jsonError(res, 503, "The card did not give the file; try again");
  if (got == config::ConfigLoader::FileRead::Oversized) return jsonError(res, 413, "File too large; use the raw editor");
  if (got == config::ConfigLoader::FileRead::Missing || text.empty()) {
    jsonResp(res, 200, "{}");
    return;
  }

  toml::Value root;
  const toml::Error e = toml::parse(text, root);
  if (safepath::sameFile(path, kSecretsPath)) std::fill(text.begin(), text.end(), '\0');

  if (e.failed()) {
    char msg[160];
    snprintf(msg, sizeof(msg), "%s line %d: %s — use the raw editor to fix it",
             path, e.line, toml::codeName(e.code));
    return jsonError(res, 422, msg);
  }

  const size_t n = web::json::fromToml(root, resp_, sizeof(resp_));
  if (n == 0) return jsonError(res, 500, "File too large");
  jsonResp(res, 200, resp_);
}

// ---------------------------------------------------------------------------
// Validation
// ---------------------------------------------------------------------------

bool WebApi::checkConfigText(const char* path, const char* text, size_t len,
                              std::string& why, std::string& warnings) {
  // The card is FAT: `/config/Settings.toml` is the settings file, and must be checked as the settings file.
  const bool isSettings = safepath::sameFile(path, kSettingsPath);
  const bool isContacts = safepath::sameFile(path, kContactsPath);
  const bool isSecrets  = safepath::sameFile(path, kSecretsPath);
  if (!isSettings && !isContacts && !isSecrets) return true;

  OneFileStore vs;
  vs.path = isSettings ? kSettingsPath : isContacts ? kContactsPath : kSecretsPath;   // the loader's own name
  vs.data = std::string(text, len);
  config::ConfigLoader loader(vs);
  const auto result = loader.load();

  for (const auto& d : result.diagnostics) {
    // The other two files are not in the one-file store, which cannot list: they are missing or unreadable to it.
    if (d.code == config::Diagnostic::Code::MissingFile || d.code == config::Diagnostic::Code::UnreadableFile) continue;

    const std::string msg = [&]() -> std::string {
      if (d.code == config::Diagnostic::Code::SyntaxError && d.args.size() >= 3) {
        return std::string(d.args[0]) + " line " + d.args[1] + ": " + d.args[2];
      }
      return formatDiagnostic(d);
    }();

    if (isSecrets) {
      why = msg;
      return false;
    }
    // A value of the wrong type is rejected at start-up too and the key then keeps its default, so
    // storing it would only move the failure to the next boot (the page once wrote "" for a list).
    if (d.code == config::Diagnostic::Code::SyntaxError || d.code == config::Diagnostic::Code::WrongType) {
      why = msg;
      return false;
    }
    if (!warnings.empty()) warnings += "; ";
    warnings += msg;
  }

  // The PIN's own rule (4 to 8 digits or empty) is the loader's, above, like every other rule of the file.
  if (isSecrets && result.webPassword.size() < kMinWebPassword) {
    why = "web_password: at least 4 characters required";
    return false;
  }
  return true;
}

bool WebApi::commit(const char* path, const char* data, size_t len,
                    http::Response& res, const std::string& warnings) {
  if (!store_.write(path, std::string_view(data, len))) {
    jsonError(res, 500, "Write to card failed");
    return false;
  }
  char line[64 + safepath::kMaxPath];
  snprintf(line, sizeof(line), "WEB: %s written (%u bytes)", path, (unsigned)len);
  app_.log(line);
  if (safepath::sameFile(path, kSettingsPath)) app_.settingsReplacedOnCard();
  ok(res, warnings.c_str());
  return true;
}

void WebApi::putConfigJson(const char* path, const http::Request& req, http::Response& res) {
  if (req.contentLength == 0 || req.contentLength > kMaxConfigFile)
    return jsonError(res, 413, "Too large or empty");

  toml::Value root;
  std::string parseError;
  if (!web::json::toToml(req.body, req.contentLength, root, parseError) ||
      root.type() != toml::Value::Type::Table)
    return jsonError(res, 400, "Expected a JSON object");

  const std::string text = toml::emit(root);
  if (text.size() > kMaxConfigFile) return jsonError(res, 413, "Result too large");

  std::string why, warnings;
  if (!checkConfigText(path, text.c_str(), text.size(), why, warnings))
    return jsonError(res, 422, why.c_str());
  commit(path, text.c_str(), text.size(), res, warnings);
}

// ---------------------------------------------------------------------------
// File browser
// ---------------------------------------------------------------------------

namespace {

// A decimal (base 10) or hexadecimal (base 16) number of query parameter `name`: digits only, at most 16.
bool queryNumber(const char* query, const char* name, int base, uint64_t& out) {
  char text[20];
  if (!queryValue(query, name, text, sizeof(text)) || !text[0] || strlen(text) > 16) return false;
  out = 0;
  for (const char* p = text; *p; ++p) {
    const int d = base == 16 ? hexDigit(*p) : (*p >= '0' && *p <= '9' ? *p - '0' : -1);
    if (d < 0) return false;
    out = out * (uint64_t)base + (uint64_t)d;
  }
  return true;
}

}  // namespace


bool WebApi::queryPath(const http::Request& req, char* out, size_t size, http::Response& res) {
  if (!queryValue(req.query, "path", out, size) || !safepath::valid(out)) {
    jsonError(res, 400, "path= missing or not a valid path");
    return false;
  }
  return true;
}

void WebApi::listFiles(const http::Request& req, http::Response& res) {
  char path[safepath::kMaxPath + 1];
  if (!queryValue(req.query, "path", path, sizeof(path))) snprintf(path, sizeof(path), "/");
  if (!safepath::valid(path)) return jsonError(res, 400, "Not a valid path");

  // The entries come sorted by name. A folder whose list does not fit one answer (a books folder of a few hundred
  // long names) comes in pieces: an answer that stops early names its last entry ("next"), and after=<name> asks
  // for the entries behind that name. A name, not a place in the list: a file deleted or renamed between two
  // pieces moves no other entry out of its piece.
  char after[safepath::kMaxPath + 1] = {};
  char any[sizeof(req.query)];   // any value fits: it is part of the query
  const bool paged = queryValue(req.query, "after", any, sizeof(any));
  if (paged && (strlen(any) >= sizeof(after) || !queryValue(req.query, "after", after, sizeof(after))))
    return jsonError(res, 400, "after= is not a name");

  std::vector<FileEntry> entries;
  if (!store_.list(path, entries)) return jsonError(res, 404, "Directory not found");
  // FAT does not tell upper from lower case: neither does the order (byte order where only case differs).
  auto before = [](const std::string& a, const std::string& b) {
    const size_t n = std::min(a.size(), b.size());
    for (size_t k = 0; k < n; ++k) {
      const int x = tolower((unsigned char)a[k]), y = tolower((unsigned char)b[k]);
      if (x != y) return x < y;
    }
    return a.size() != b.size() ? a.size() < b.size() : a < b;
  };
  std::sort(entries.begin(), entries.end(), [&](const FileEntry& a, const FileEntry& b) { return before(a.name, b.name); });

  size_t n = 0;
  auto puts = [&](const char* s) { while (*s && n + 1 < sizeof(resp_)) resp_[n++] = *s++; };
  constexpr size_t kTail = 16 + 6 * safepath::kMaxPath;   // room kept for `],"next":"<name>"}`

  puts("{\"path\":");
  appendJsonStr(resp_, sizeof(resp_), n, path);
  puts(",\"entries\":[");
  size_t i = 0;
  if (paged) {
    const std::string last(after);
    while (i < entries.size() && !before(last, entries[i].name)) ++i;
  }
  const size_t first = i;
  for (; i < entries.size(); ++i) {
    const FileEntry& e = entries[i];
    char one[64 + 6 * safepath::kMaxPath];
    size_t m = 0;
    if (i > first) one[m++] = ',';
    memcpy(one + m, "{\"name\":", 8);
    m += 8;
    appendJsonStr(one, sizeof(one), m, e.name);
    m += (size_t)snprintf(one + m, sizeof(one) - m, ",\"size\":%llu,\"dir\":%s}", (unsigned long long)e.size,
                          e.isDir ? "true" : "false");
    if (n + m + kTail >= sizeof(resp_)) break;
    memcpy(resp_ + n, one, m);
    n += m;
  }
  if (i < entries.size() && i > first) {
    puts("],\"next\":");
    appendJsonStr(resp_, sizeof(resp_), n, entries[i - 1].name);
    puts("}");
  } else {
    puts("]}");
  }
  resp_[n] = '\0';

  jsonResp(res, 200, resp_);
}

void WebApi::getFile(const http::Request& req, http::Response& res) {
  char path[safepath::kMaxPath + 1];
  if (!queryPath(req, path, sizeof(path), res)) return;
  const int64_t size = store_.fileSize(path);
  if (size < 0) return jsonError(res, 404, "File not found");

  // from=<offset>: the piece from there on, so that the page and curl read a whole log, one buffer at a time.
  char fromText[12];
  const bool piece = queryValue(req.query, "from", fromText, sizeof(fromText));
  uint32_t from = 0;
  if (piece) {
    if (!fromText[0] || strlen(fromText) > 9) return jsonError(res, 400, "from= is not a byte offset");
    for (const char* p = fromText; *p; ++p) {
      if (*p < '0' || *p > '9') return jsonError(res, 400, "from= is not a byte offset");
      from = from * 10 + (uint32_t)(*p - '0');
    }
  }

  const bool tail = safepath::endsWith(path, ".log");
  const size_t cap = sizeof(resp_) - 1;
  std::string text;
  if (piece)     store_.readAt(path, from, text, cap);
  else if (tail) store_.readTail(path, text, cap);
  else           store_.read(path, text, cap);

  const size_t n = text.size() <= cap ? text.size() : cap;
  memcpy(resp_, text.data(), n);
  resp_[n] = '\0';

  res.status = 200;
  res.contentType = "text/plain; charset=utf-8";
  res.body = resp_;
  res.length = n;
  if (piece) {
    // A piece that is not the whole file is marked like a cut one, so that the editor does not save it back.
    const bool whole = from == 0 && (size_t)size <= n;
    snprintf(pieceHeader_, sizeof(pieceHeader_), "X-File-From: %lu\r\nX-File-Size: %llu%s", (unsigned long)from,
             (unsigned long long)size, whole ? "" : "\r\nX-Truncated: 1");
    res.extraHeader = pieceHeader_;
  } else if ((size_t)size > n) {
    res.extraHeader = "X-Truncated: 1";
  }
}

void WebApi::putFile(const http::Request& req, http::Response& res) {
  char path[safepath::kMaxPath + 1];
  if (!queryPath(req, path, sizeof(path), res)) return;
  if (strlen(path) < 2 || path[strlen(path) - 1] == '/')
    return jsonError(res, 400, "A file name is required");
  if (req.contentLength > http::kMaxBody) return jsonError(res, 413, "Too large");

  std::string why, warnings;
  if (safepath::inConfigDir(path) &&
      !checkConfigText(path, req.body, req.contentLength, why, warnings))
    return jsonError(res, 422, why.c_str());
  commit(path, req.body, req.contentLength, res, warnings);
}

void WebApi::deleteFile(const http::Request& req, http::Response& res) {
  char path[safepath::kMaxPath + 1];
  if (!queryPath(req, path, sizeof(path), res)) return;
  if (safepath::sameFile(path, kSecretsPath))
    return jsonError(res, 403, "secrets.toml holds the web password and cannot be deleted here");
  if (store_.fileSize(path) < 0) return jsonError(res, 404, "File not found");
  if (!store_.remove(path)) return jsonError(res, 500, "Delete failed");

  char line[64 + safepath::kMaxPath];
  snprintf(line, sizeof(line), "WEB: %s %s deleted",
           safepath::endsWith(path, ".log") ? "log" : "file", path);
  app_.log(line);
  ok(res);
}

// ---------------------------------------------------------------------------
// Books (D-84)
// ---------------------------------------------------------------------------

void WebApi::bookError(web::BookUpload::Result r, http::Response& res) {
  using R = web::BookUpload::Result;
  switch (r) {
    case R::BadName:     return jsonError(res, 400, "Not a book name: a .txt or .epub file name without / \\ : * ? \" < > |");
    case R::BadSize:     return jsonError(res, 400, "Wrong size");
    case R::UnknownId:   return jsonError(res, 409, "No such upload; start again");
    case R::NoChecksum:  return jsonError(res, 400, "crc= missing on the last piece");
    case R::Damaged:     return jsonError(res, 422, "The book did not arrive intact; send it again");
    case R::NotFound:    return jsonError(res, 404, "No such book");
    case R::NoRoom: {
      const int64_t free = books_.freeBytes();
      snprintf(resp_, sizeof(resp_), "{\"error\":\"Not enough space on the card\",\"free\":%lld}", (long long)free);
      return jsonResp(res, 507, resp_);
    }
    case R::WrongOffset:
      snprintf(resp_, sizeof(resp_), "{\"error\":\"Expected another offset\",\"received\":%llu}",
               (unsigned long long)books_.received());
      return jsonResp(res, 409, resp_);
    default:             return jsonError(res, 500, "Writing to the card failed");
  }
}

void WebApi::listBooks(http::Response& res) {
  std::vector<FileEntry> books;
  books_.list(books);
  size_t n = 0;
  auto puts = [&](const char* s) { while (*s && n + 1 < sizeof(resp_)) resp_[n++] = *s++; };
  char tmp[96];
  snprintf(tmp, sizeof(tmp), "{\"free\":%lld,\"max\":%llu,\"books\":[", (long long)books_.freeBytes(),
           (unsigned long long)web::BookUpload::kMaxBook);
  puts(tmp);
  bool complete = true;
  size_t shown = 0;
  for (const FileEntry& e : books) {
    // A name of 120 bytes may need six times that escaped; the end of the answer needs about 30.
    if (n + e.name.size() * 6 + 64 >= sizeof(resp_)) {
      complete = false;
      break;
    }
    if (shown++) puts(",");
    puts("{\"name\":");
    appendJsonStr(resp_, sizeof(resp_), n, e.name);
    snprintf(tmp, sizeof(tmp), ",\"size\":%llu}", (unsigned long long)e.size);
    puts(tmp);
  }
  puts(complete ? "],\"complete\":true}" : "],\"complete\":false}");
  resp_[n] = '\0';
  jsonResp(res, 200, resp_);
}

// POST /api/books/start?size=<bytes>, the body the book's name in UTF-8.
void WebApi::startBook(const http::Request& req, http::Response& res) {
  uint64_t size = 0;
  if (!queryNumber(req.query, "size", 10, size)) return jsonError(res, 400, "size= missing or not a number");
  uint32_t id = 0;
  const auto r = books_.start(std::string_view(req.body ? req.body : "", req.contentLength), size, id);
  if (r != web::BookUpload::Result::Ok) return bookError(r, res);
  snprintf(resp_, sizeof(resp_), "{\"ok\":true,\"id\":%u}", (unsigned)id);
  jsonResp(res, 200, resp_);
}

// PUT /api/books/part?id=<id>&at=<offset>[&crc=<hex>], the body the bytes from there on.
void WebApi::bookPart(const http::Request& req, http::Response& res) {
  uint64_t id = 0, at = 0, crc = 0;
  if (!queryNumber(req.query, "id", 10, id) || !queryNumber(req.query, "at", 10, at))
    return jsonError(res, 400, "id= or at= missing or not a number");
  const bool hasCrc = strstr(req.query, "crc=") != nullptr;
  if (hasCrc && (!queryNumber(req.query, "crc", 16, crc) || crc > 0xFFFFFFFFull))
    return jsonError(res, 400, "crc= is not a CRC-32 in hexadecimal");
  const auto r = books_.part((uint32_t)id, at, std::string_view(req.body ? req.body : "", req.contentLength),
                             hasCrc, (uint32_t)crc);
  if (r == web::BookUpload::Result::Ok) {
    snprintf(resp_, sizeof(resp_), "{\"ok\":true,\"received\":%llu}", (unsigned long long)books_.received());
    return jsonResp(res, 200, resp_);
  }
  if (r != web::BookUpload::Result::Done && r != web::BookUpload::Result::DoneBefore) return bookError(r, res);
  if (r == web::BookUpload::Result::Done) {   // the same last piece again (a lost answer) is logged once
    char line[200];
    snprintf(line, sizeof(line), "WEB: book %s added (%llu bytes)", books_.path().c_str(),
             (unsigned long long)books_.received());
    app_.log(line);
  }
  snprintf(resp_, sizeof(resp_), "{\"ok\":true,\"received\":%llu,\"done\":true}",
           (unsigned long long)books_.received());
  jsonResp(res, 200, resp_);
}

// POST /api/books/delete, the body the book's name in UTF-8.
void WebApi::deleteBook(const http::Request& req, http::Response& res) {
  const auto r = books_.remove(std::string_view(req.body ? req.body : "", req.contentLength));
  if (r != web::BookUpload::Result::Done) return bookError(r, res);
  char line[200];
  snprintf(line, sizeof(line), "WEB: book %s deleted", books_.removed().c_str());
  app_.log(line);
  ok(res);
}

// ---------------------------------------------------------------------------
// Backup and restore
// ---------------------------------------------------------------------------

// A ZIP archive of the configuration the page edits, byte for byte (owner, 2026-10-08: no character of a file
// can break the format, and a Mac opens it with a double click). A file the card does not have is not in it.
void WebApi::backup(http::Response& res) {
  std::vector<zip::Entry> entries;
  for (const BackupFile& f : kBackupFiles) {
    std::string text;
    if (store_.fileSize(f.path) < 0 || !store_.read(f.path, text, kMaxConfigFile)) continue;
    entries.push_back({f.name, std::move(text)});
  }
  archive_ = zip::write(entries, app_.epochUtc());
  res.status = 200;
  res.contentType = "application/zip";
  res.body = archive_.data();
  res.length = archive_.size();
  res.extraHeader = "Content-Disposition: attachment; filename=\"phone-os-backup.zip\"";
}

// The checks of 4.0's restore, for the archive: the request's size (http::kMaxBody), each file's size
// (kMaxConfigFile), only the known files and each once, every file validated as the device would read it
// before anything is written, and each written through the card's safe write.
void WebApi::restore(const http::Request& req, http::Response& res) {
  if (req.contentLength == 0) return jsonError(res, 400, "Empty body");

  std::vector<zip::Entry> entries;
  std::string why;
  if (!zip::read(req.body, req.contentLength, kMaxConfigFile, 8, entries, why)) return jsonError(res, 422, why.c_str());
  const char* paths[2] = {nullptr, nullptr};
  const zip::Entry* files[2] = {nullptr, nullptr};
  for (const zip::Entry& e : entries) {
    size_t i = 0;
    while (i < 2 && e.name != kBackupFiles[i].name) ++i;
    if (i == 2) {
      snprintf(resp_, sizeof(resp_), "%.60s is not a file a backup restores", e.name.c_str());
      std::string reason(resp_);
      return jsonError(res, 422, reason.c_str());
    }
    if (files[i]) return jsonError(res, 422, "A file is in the archive twice");
    files[i] = &e;
    paths[i] = kBackupFiles[i].path;
  }
  std::string warnings;
  for (size_t i = 0; i < 2; ++i) {
    if (!files[i]) continue;
    std::string w;
    if (!checkConfigText(paths[i], files[i]->data.data(), files[i]->data.size(), why, w))
      return jsonError(res, 422, (std::string(kBackupFiles[i].name) + ": " + why).c_str());
    if (!w.empty()) warnings += (warnings.empty() ? "" : "; ") + w;
  }
  for (size_t i = 0; i < 2; ++i)
    if (files[i] && !commit(paths[i], files[i]->data.data(), files[i]->data.size(), res, warnings)) return;
}

// ---------------------------------------------------------------------------
// Language routes
// ---------------------------------------------------------------------------

void WebApi::languages(http::Response& res) {
  const auto langs = translator_.languages();
  size_t n = 0;
  auto puts = [&](const char* s) { while (*s && n + 1 < sizeof(resp_)) resp_[n++] = *s++; };

  puts("[");
  bool first = true;
  for (const auto& lang : langs) {
    if (!first) puts(",");
    first = false;
    puts("{\"code\":");
    appendJsonStr(resp_, sizeof(resp_), n, lang.code);
    puts(",\"name\":");
    appendJsonStr(resp_, sizeof(resp_), n, lang.name);
    puts(",\"native\":");
    appendJsonStr(resp_, sizeof(resp_), n, lang.native);
    puts("}");
  }
  puts("]");
  if (n + 1 >= sizeof(resp_)) return jsonError(res, 500, "Too many languages");
  resp_[n] = '\0';
  jsonResp(res, 200, resp_);
}

void WebApi::langCatalog(const char* code, http::Response& res, CatalogPart part, const char* tab) {
  if (*code == '\0') return jsonError(res, 400, "Language code missing");

  // The page can be had in every language the device has, and in one only the page has (a user
  // catalog for the page alone); a language without a web catalog is English on the page.
  translator_.ensureWeb();
  bool found = false;
  for (const auto& lang : translator_.languages()) found = found || lang.code == code;
  for (const auto& web : translator_.webLanguages()) found = found || web == code;
  if (!found) return jsonError(res, 404, "Language not found");

  // The page's words come in pieces because one buffer (kResponseMax, 12288 bytes) is too tight for all of
  // them: the shipped French set is about 12 KB (words 2.4, labels 3.7, help 6.1), a user catalog with longer
  // sentences would not fit, and the whole language would then be a 500. The words and the labels are what the
  // page needs to be usable. The help texts come per tab (D-56): the page asks for the ones of a tab when the
  // parent first opens it, so the largest answer is the help of one tab, 1 to 2.5 KB, and not all of them
  // (test_sim_web: the words and the labels stay under half of the buffer, the help of a tab under a quarter).
  std::set<std::string> helpKeys;  // the help keys of the tab, when the part is Help
  if (part == CatalogPart::Help) {
    bool known = false;
    for (const config::KeyDef& kd : config::kKeys) {
      if (strcmp(kd.tab, tab) != 0) continue;
      known = true;
      if (*kd.help) helpKeys.insert(kd.help);
      for (const config::SectionDef& sd : config::kSections)
        if (strcmp(sd.file, kd.file) == 0 && strcmp(sd.name, kd.section) == 0 && *sd.help) helpKeys.insert(sd.help);
    }
    if (!known) return jsonError(res, 404, "Tab not found");
  }
  const std::string codeStr(code);
  const auto webKeys = translator_.webTextsByPrefix(codeStr, "web.");
  const auto cfgKeys = translator_.webTextsByPrefix(codeStr, "config.");

  size_t n = 0;
  auto puts = [&](const char* s) { while (*s && n + 1 < sizeof(resp_)) resp_[n++] = *s++; };
  puts("{");
  bool first = true;
  auto emit = [&](const std::string& k, const std::string& v) {
    if (!first) puts(",");
    first = false;
    appendJsonStr(resp_, sizeof(resp_), n, k);
    puts(":");
    appendJsonStr(resp_, sizeof(resp_), n, v);
  };
  if (part == CatalogPart::Words) {
    for (const auto& kv : webKeys) emit(kv.first, kv.second);
  }
  const std::string want = part == CatalogPart::Help ? ".help" : ".label";
  if (part != CatalogPart::Words) {
    for (const auto& kv : cfgKeys) {
      if (kv.first.size() < want.size() || kv.first.compare(kv.first.size() - want.size(), want.size(), want) != 0) continue;
      if (part == CatalogPart::Help && helpKeys.count(kv.first) == 0) continue;
      emit(kv.first, kv.second);
    }
  }
  if (n + 1 >= sizeof(resp_)) return jsonError(res, 500, "Response too large");
  puts("}");
  resp_[n] = '\0';
  jsonResp(res, 200, resp_);
}
