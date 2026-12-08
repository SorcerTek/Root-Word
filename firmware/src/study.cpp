#include "study.h"

#include <algorithm>

namespace study {

std::vector<Guide> guides(fs::FS& fs, const String& root) {
  std::vector<Guide> out;
  File dir = fs.open(root + "/study");
  if (!dir || !dir.isDirectory()) return out;
  std::vector<String> files;
  for (File e = dir.openNextFile(); e; e = dir.openNextFile()) {
    String name = e.name();
    int slash = name.lastIndexOf('/');
    if (slash >= 0) name = name.substring(slash + 1);
    bool isDir = e.isDirectory();
    e.close();
    if (!isDir && !name.startsWith(".") && name.endsWith(".txt")) files.push_back(name);
  }
  dir.close();
  std::sort(files.begin(), files.end(), [](const String& a, const String& b) { return a < b; });
  for (auto& name : files) {
    File f = fs.open(root + "/study/" + name, FILE_READ);
    if (!f) continue;
    Guide g;
    g.file = name;
    bool inBody = false;
    while (f.available()) {
      String line = f.readStringUntil('\n');
      if (line.endsWith("\r")) line.remove(line.length() - 1);
      if (inBody) {
        g.body.push_back(line);
        continue;
      }
      String t = line;
      t.trim();
      if (t == "---") {
        inBody = true;
        continue;
      }
      int colon = t.indexOf(':');
      if (colon <= 0) continue;
      String key = t.substring(0, colon), value = t.substring(colon + 1);
      key.toLowerCase();
      value.trim();
      if (key == "title") g.title = value;
      else if (key == "about") g.about = value;
      else if (key == "read") g.read = value;
      else if (key == "note") g.note = value;
    }
    f.close();
    if (g.title.isEmpty()) g.title = name.substring(0, name.length() - 4);
    out.push_back(g);
  }
  return out;
}

const char* bookGroup(int b) {
  if (b < 5) return "the Law, the five books of Moses";
  if (b < 17) return "the books of history";
  if (b < 22) return "the books of poetry and wisdom";
  if (b < 27) return "the major prophets";
  if (b < 39) return "the minor prophets";
  if (b < 43) return "the four Gospels";
  if (b == 43) return "the history of the early church";
  if (b < 57) return "the letters of Paul";
  if (b < 65) return "the general letters";
  return "the book of prophecy that closes the Bible";
}

}  // namespace study
