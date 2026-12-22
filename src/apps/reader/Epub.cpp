#include "apps/reader/Epub.h"

#include "apps/reader/Flow.h"
#include "apps/reader/Xml.h"

namespace apps {
namespace reader {

namespace {

Epub::Error fromZip(Zip::Error e) {
  switch (e) {
    case Zip::Error::None: return Epub::Error::None;
    case Zip::Error::Unreadable: return Epub::Error::Unreadable;
    case Zip::Error::NotZip: return Epub::Error::NotEpub;
    case Zip::Error::TooLarge: return Epub::Error::TooLarge;
    case Zip::Error::Unsupported: case Zip::Error::Broken: break;
  }
  return Epub::Error::Broken;
}

// The font obfuscation of the IDPF and of Adobe only scrambles embedded fonts, which the reader does not use; any
// other algorithm in encryption.xml encrypts the text.
bool encryptsText(const std::string& x) {
  size_t pos = 0;
  while (pos < x.size()) {
    if (x[pos] != '<') {
      ++pos;
      continue;
    }
    xml::Tag t;
    if (!xml::scan(x, pos, t) || t.closing || !xml::is(t, "EncryptionMethod")) continue;
    const std::string algorithm = xml::attr(t, "Algorithm");
    if (algorithm != "http://www.idpf.org/2008/embedding" && algorithm != "http://ns.adobe.com/pdf/enc#RC") return true;
  }
  return false;
}

}  // namespace

Epub::Error Epub::open(ByteSource& source) {
  title_.clear();
  language_.clear();
  chapters_.clear();
  const Error e = fromZip(zip_.open(source));
  if (e != Error::None) return e == Error::Broken ? Error::NotEpub : e;
  if (zip_.find("META-INF/rights.xml")) return Error::Protected;
  if (const Zip::Entry* enc = zip_.find("META-INF/encryption.xml")) {
    std::string x;
    if (zip_.read(*enc, x, kMaxPackage) != Zip::Error::None || encryptsText(x)) return Error::Protected;
  }
  return package();
}

Epub::Error Epub::package() {
  const Zip::Entry* container = zip_.find("META-INF/container.xml");
  if (!container) return Error::NotEpub;
  std::string x;
  Error e = fromZip(zip_.read(*container, x, kMaxPackage));
  if (e != Error::None) return e == Error::Broken ? Error::NotEpub : e;
  std::string opf;
  for (size_t pos = 0; pos < x.size() && opf.empty();) {
    if (x[pos] != '<') {
      ++pos;
      continue;
    }
    xml::Tag t;
    if (xml::scan(x, pos, t) && !t.closing && xml::is(t, "rootfile")) opf = xml::attr(t, "full-path");
  }
  const Zip::Entry* entry = opf.empty() ? nullptr : zip_.find(opf);
  if (!entry) return Error::NotEpub;
  e = fromZip(zip_.read(*entry, x, kMaxPackage));
  if (e != Error::None) return e == Error::Broken ? Error::NotEpub : e;

  struct Item {
    std::string id, href, type, properties;
  };
  std::vector<Item> manifest;
  std::vector<std::string> spine;
  std::string ncxId;
  enum class In : uint8_t { None, Title, Language } in = In::None;
  std::string title, language;
  size_t pos = 0;
  while (pos < x.size()) {
    if (x[pos] != '<') {
      if (in == In::Title) xml::appendText(x, pos, title);
      else if (in == In::Language) xml::appendText(x, pos, language);
      else while (pos < x.size() && x[pos] != '<') ++pos;
      continue;
    }
    xml::Tag t;
    if (!xml::scan(x, pos, t)) continue;
    if (xml::is(t, "title")) {
      // The first dc:title only: a book may have a subtitle or a series as further titles.
      if (!t.closing && !t.selfClosing && title_.empty() && title.empty()) in = In::Title;
      else if (in == In::Title) {
        title_ = xml::trimmed(title);
        in = In::None;
      }
    } else if (xml::is(t, "language")) {
      if (!t.closing && !t.selfClosing && language.empty()) in = In::Language;
      else if (in == In::Language) {
        language_ = xml::trimmed(language);
        in = In::None;
      }
    } else if (t.closing) {
      continue;
    } else if (xml::is(t, "item")) {
      manifest.push_back({xml::attr(t, "id"), xml::resolve(opf, xml::attr(t, "href")), xml::attr(t, "media-type"),
                          xml::attr(t, "properties")});
    } else if (xml::is(t, "spine")) {
      ncxId = xml::attr(t, "toc");
    } else if (xml::is(t, "itemref")) {
      if (xml::attr(t, "linear") != "no") spine.push_back(xml::attr(t, "idref"));
    }
  }
  for (const std::string& id : spine) {
    for (const Item& item : manifest) {
      if (item.id != id) continue;
      const Zip::Entry* file = zip_.find(item.href);
      if (file) chapters_.push_back({item.href, file->size, std::string()});
      break;
    }
  }
  if (chapters_.empty()) return Error::NoChapters;
  // The table of contents only gives the chapters their titles; a missing or broken one costs nothing else.
  for (const Item& item : manifest) {
    if (item.properties.find("nav") != std::string::npos) {
      contents(item.href, true);
      return Error::None;
    }
  }
  for (const Item& item : manifest) {
    if (item.id == ncxId || item.type == "application/x-dtbncx+xml") {
      contents(item.href, false);
      break;
    }
  }
  return Error::None;
}

void Epub::contents(const std::string& path, bool nav) {
  const Zip::Entry* entry = zip_.find(path);
  std::string x;
  if (!entry || zip_.read(*entry, x, kMaxPackage) != Zip::Error::None) return;
  auto name = [&](const std::string& href, const std::string& label) {
    const std::string target = xml::resolve(path, href);
    const std::string text = xml::trimmed(label);
    if (text.empty()) return;
    for (Chapter& c : chapters_) {
      if (c.path == target) {
        if (c.title.empty()) c.title = text;
        return;
      }
    }
  };
  int navDepth = 0;   // inside <nav epub:type="toc">
  bool inLabel = false;
  std::string href, label;
  size_t pos = 0;
  while (pos < x.size()) {
    if (x[pos] != '<') {
      if (inLabel) xml::appendText(x, pos, label);
      else while (pos < x.size() && x[pos] != '<') ++pos;
      continue;
    }
    xml::Tag t;
    if (!xml::scan(x, pos, t)) continue;
    if (nav) {
      if (xml::is(t, "nav")) {
        if (t.closing) {
          if (navDepth) --navDepth;
        } else if (navDepth) {
          ++navDepth;
        } else {
          std::string type = xml::attr(t, "epub:type");
          if (type.empty()) type = xml::attr(t, "type");
          if (type.find("toc") != std::string::npos) navDepth = 1;
        }
      } else if (navDepth && xml::is(t, "a")) {
        if (!t.closing) {
          href = xml::attr(t, "href");
          label.clear();
          inLabel = !t.selfClosing;
        } else if (inLabel) {
          name(href, label);
          inLabel = false;
        }
      }
    } else if (xml::is(t, "text")) {
      inLabel = !t.closing && !t.selfClosing;
      if (inLabel) label.clear();
    } else if (xml::is(t, "content") && !t.closing) {
      name(xml::attr(t, "src"), label);
      label.clear();
    }
  }
}

Epub::Error Epub::chapter(size_t index, std::string& out) {
  out.clear();
  if (index >= chapters_.size()) return Error::NoChapters;
  const Zip::Entry* entry = zip_.find(chapters_[index].path);
  if (!entry) return Error::Broken;
  std::string x;
  const Error e = fromZip(zip_.read(*entry, x, kMaxChapter));
  if (e != Error::None) return e;
  out = flow::fromXhtml(x);
  x.clear();
  x.shrink_to_fit();
  if (out.capacity() > out.size() + out.size() / 4 + 4096) out.shrink_to_fit();   // a chapter of pictures has little text
  return Error::None;
}

}  // namespace reader
}  // namespace apps
