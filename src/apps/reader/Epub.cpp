#include "apps/reader/Epub.h"

#include "apps/reader/Flow.h"
#include "apps/reader/Xml.h"

#include <algorithm>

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
  live_ = SIZE_MAX;
  failed_ = Failed();
  marks_.clear();
  cursor_ = Cursor();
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
    std::string id, href;
    bool nav = false;   // the navigation document (EPUB 3)
    bool ncx = false;   // an NCX (EPUB 2)
  };
  size_t paths = 0;   // the bytes of the manifest's paths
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
      if (manifest.size() >= kMaxSections) return Error::NotEpub;
      Item item{xml::attr(t, "id"), xml::resolve(opf, xml::attr(t, "href"))};
      paths += item.href.size();
      if (item.href.size() > kMaxPath || paths > kMaxPaths) return Error::NotEpub;
      item.nav = xml::attr(t, "properties").find("nav") != std::string::npos;
      item.ncx = xml::attr(t, "media-type") == "application/x-dtbncx+xml";
      manifest.push_back(std::move(item));
    } else if (xml::is(t, "spine")) {
      ncxId = xml::attr(t, "toc");
    } else if (xml::is(t, "itemref")) {
      if (xml::attr(t, "linear") != "no") spine.push_back(xml::attr(t, "idref"));
      if (spine.size() > kMaxSections) return Error::NotEpub;
    }
  }
  // The manifest by id (the first of an id, as a reader of the package in order finds it).
  std::vector<uint32_t> byId(manifest.size());
  for (uint32_t i = 0; i < byId.size(); ++i) byId[i] = i;
  std::stable_sort(byId.begin(), byId.end(), [&](uint32_t a, uint32_t b) { return manifest[a].id < manifest[b].id; });
  size_t sections = 0;
  for (const std::string& id : spine) {
    const auto at = std::lower_bound(byId.begin(), byId.end(), id,
                                     [&](uint32_t i, const std::string& v) { return manifest[i].id < v; });
    if (at == byId.end() || manifest[*at].id != id) continue;
    const Item& item = manifest[*at];
    const Zip::Entry* file = zip_.find(item.href);
    if (!file) continue;
    chapters_.push_back({file->name, file->size, Zip::plausible(*file), std::string()});
    sections += parts(chapters_.size() - 1);
    if (sections > kMaxSections) return Error::NotEpub;
  }
  if (chapters_.empty()) return Error::NoChapters;
  // The table of contents only gives the chapters their titles; a missing or broken one costs nothing else.
  for (const Item& item : manifest) {
    if (item.nav) {
      contents(item.href, true);
      return Error::None;
    }
  }
  for (const Item& item : manifest) {
    if (item.id == ncxId || item.ncx) {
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
  // The chapters by path (the first of a path, as in the spine's order), so that each name of the contents is one
  // search, however many there are.
  std::vector<uint32_t> byPath(chapters_.size());
  for (uint32_t i = 0; i < byPath.size(); ++i) byPath[i] = i;
  std::stable_sort(byPath.begin(), byPath.end(), [&](uint32_t a, uint32_t b) { return chapters_[a].path < chapters_[b].path; });
  auto name = [&](const std::string& href, const std::string& label) {
    const std::string target = xml::resolve(path, href);
    const std::string text = xml::trimmed(label);
    if (text.empty()) return;
    const auto at = std::lower_bound(byPath.begin(), byPath.end(), target,
                                     [&](uint32_t i, const std::string& v) { return chapters_[i].path < v; });
    if (at == byPath.end() || chapters_[*at].path != target) return;
    Chapter& c = chapters_[*at];
    if (c.title.empty()) c.title = text;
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

size_t Epub::parts(size_t chapter) const {
  if (chapter >= chapters_.size()) return 0;
  // Refused whole (too large, or a size its data cannot have): no parts to keep for it.
  if (chapters_[chapter].size > kMaxChapter || !chapters_[chapter].plausible) return 1;
  const size_t n = (size_t)(chapters_[chapter].size / kPart);
  return n ? n : 1;
}

uint64_t Epub::partStart(size_t chapter, size_t part) const {
  const size_t n = parts(chapter);
  if (part == 0 || n == 0) return 0;
  const uint64_t size = chapters_[chapter].size;
  return part >= n ? size : size * part / n;
}

Epub::Error Epub::start(size_t chapter) {
  live_ = SIZE_MAX;
  marks_.clear();
  cursor_ = Cursor();
  const Zip::Entry* entry = zip_.find(chapters_[chapter].path);
  if (!entry) return Error::Broken;
  const Error e = fromZip(zip_.stream(*entry, cursor_.inflate, kMaxChapter));
  if (e != Error::None) return e;
  live_ = chapter;
  return Error::None;
}

// The cursor at the start of the part, or before it as near as a copy or the chapter's start allows.
Epub::Error Epub::seek(size_t chapter, size_t part) {
  if (live_ != chapter) return start(chapter);
  if (cursor_.part == part) return Error::None;
  const Cursor* best = nullptr;
  for (const Cursor& m : marks_)
    if (m.part <= part && (!best || m.part > best->part)) best = &m;
  if (cursor_.part < part && (!best || best->part <= cursor_.part)) return Error::None;   // on from here
  if (best) {
    cursor_ = *best;
    return Error::None;
  }
  std::vector<Cursor> keep = std::move(marks_);   // from the start again; the copies further on still hold
  const Error e = start(chapter);
  if (e == Error::None) marks_ = std::move(keep);
  return e;
}

Epub::Error Epub::step(std::string* sink) {
  const size_t n = parts(live_);
  const uint64_t end = partStart(live_, cursor_.part + 1);
  std::string away;
  std::string& out = sink ? *sink : away;
  Cursor& c = cursor_;
  // The packed bytes the rest of this part may take: what is left of it, an eighth more and kPackedSlack.
  const uint64_t left = end - c.at;
  const uint64_t limit = c.inflate.consumed() + left + left / 8 + kPackedSlack;
  while (c.at < end) {
    if (c.raw.empty()) {
      const uint64_t want = end - c.at < InflateStream::kInputBlock ? end - c.at : InflateStream::kInputBlock;
      const InflateResult r = c.inflate.more(c.raw, (size_t)want, limit);
      if (r == InflateResult::TooLarge) return Error::Broken;
      if (r == InflateResult::Broken) return c.inflate.unreadable() ? Error::Unreadable : Error::Broken;
      if (c.raw.empty()) return Error::Broken;   // the data ends before the size the directory gives
    }
    const size_t k = (size_t)(end - c.at < c.raw.size() ? end - c.at : c.raw.size());
    c.flow.feed(std::string_view(c.raw.data(), k));
    c.raw.erase(0, k);
    c.at += k;
    c.flow.take(out);
    if (!sink) away.clear();
  }
  if (c.part + 1 == n) {
    // The last part: the stream must end here, with nothing after the size the directory gives.
    std::string after;
    if (c.inflate.more(after, 1, limit) != InflateResult::Ok || !after.empty() || !c.raw.empty() || !c.inflate.finished())
      return Error::Broken;
    out += c.flow.finish();
  }
  ++c.part;
  // A copy now and then, to come back to: kMarks a chapter at most.
  const size_t every = (n + kMarks - 1) / kMarks;
  if (c.part < n && c.part % every == 0) {
    bool have = false;
    for (const Cursor& m : marks_) have = have || m.part == c.part;
    if (!have) {
      Cursor copy;
      copy.inflate = c.inflate.mark();
      copy.flow = c.flow;
      copy.raw = c.raw;
      copy.at = c.at;
      copy.part = c.part;
      marks_.push_back(std::move(copy));
    }
  }
  return Error::None;
}

bool Epub::prepare(size_t chapter, size_t part, uint64_t budget, uint64_t* spentOut) {
  if (chapter >= chapters_.size() || part >= parts(chapter)) return true;
  failed_ = Failed();
  Error e = seek(chapter, part);
  uint64_t spent = 0;
  while (e == Error::None && cursor_.part < part) {
    if (spent >= budget) {
      if (spentOut) *spentOut = spent;
      return false;
    }
    // The work of a step: the bytes unpacked or the packed bytes read, whichever is more.
    const uint64_t from = cursor_.at;
    const uint64_t packedFrom = cursor_.inflate.consumed();
    e = step(nullptr);
    spent += std::max(cursor_.at - from, cursor_.inflate.consumed() - packedFrom);
  }
  if (spentOut) *spentOut = spent;
  if (e != Error::None) {
    live_ = SIZE_MAX;
    marks_.clear();
    failed_ = Failed{chapter, part, e};   // part() says so, without the whole way again
  }
  return true;
}

Epub::Error Epub::part(size_t chapter, size_t part, std::string& out) {
  out.clear();
  if (chapter >= chapters_.size()) return Error::NoChapters;
  if (part >= parts(chapter)) return Error::NoChapters;
  if (failed_.chapter == chapter && failed_.part == part) {
    const Error known = failed_.error;
    failed_ = Failed();   // the next try reads again (a card that failed once may answer)
    return known;
  }
  Error e = seek(chapter, part);
  while (e == Error::None && cursor_.part < part) e = step(nullptr);
  if (e == Error::None) e = step(&out);
  if (e != Error::None) {
    live_ = SIZE_MAX;   // read again from the start next time (a card that failed once may answer)
    marks_.clear();
    out.clear();
    return e;
  }
  if (out.capacity() > out.size() + out.size() / 4 + 4096) out.shrink_to_fit();   // a chapter of pictures has little text
  return Error::None;
}

Epub::Error Epub::chapter(size_t index, std::string& out) {
  out.clear();
  if (index >= chapters_.size()) return Error::NoChapters;
  std::string piece;
  for (size_t p = 0; p < parts(index); ++p) {
    const Error e = part(index, p, piece);
    if (e != Error::None) {
      out.clear();
      return e;
    }
    out += piece;
  }
  return Error::None;
}

}  // namespace reader
}  // namespace apps
