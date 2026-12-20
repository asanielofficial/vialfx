// Licensed under GPL-3.0-or-later.
#include "pack_registry.h"

#include "json/json.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>

#if defined(_WIN32)
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #include <windows.h>
#else
  #include <dirent.h>
  #include <dlfcn.h>
  #include <sys/stat.h>
#endif

namespace vial_packs {

  using json = nlohmann::json;

  int compareVersions(const std::string& a, const std::string& b) {
    auto parts = [](const std::string& v) {
      std::vector<int> out;
      std::stringstream ss(v);
      std::string item;
      while (std::getline(ss, item, '.'))
        out.push_back(std::atoi(item.c_str()));
      return out;
    };
    std::vector<int> x = parts(a), y = parts(b);
    for (size_t i = 0; i < std::max(x.size(), y.size()); ++i) {
      int p = i < x.size() ? x[i] : 0, q = i < y.size() ? y[i] : 0;
      if (p != q)
        return p < q ? -1 : 1;
    }
    return 0;
  }

  std::vector<std::string> defaultFolders(const std::string& custom) {
    std::vector<std::string> folders;
    auto env = [](const char* name) { const char* v = std::getenv(name); return std::string(v ? v : ""); };
#if defined(_WIN32)
    std::string common = env("CommonProgramFiles");
    if (common.empty())
      common = "C:\\Program Files\\Common Files";
    folders.push_back(common + "\\Vial\\Effects");
    if (!env("LOCALAPPDATA").empty())
      folders.push_back(env("LOCALAPPDATA") + "\\Vial\\Effects");
#elif defined(__APPLE__)
    folders.push_back("/Library/Audio/Plug-Ins/Vial/Effects");
    if (!env("HOME").empty())
      folders.push_back(env("HOME") + "/Library/Audio/Plug-Ins/Vial/Effects");
#else
    folders.push_back("/usr/lib/vial/effects");
    if (!env("HOME").empty())
      folders.push_back(env("HOME") + "/.vial/effects");
#endif
    if (!custom.empty())
      folders.push_back(custom);
    if (!env("VIAL_EFFECT_PACKS").empty())   // for developers and tests: one more folder
      folders.push_back(env("VIAL_EFFECT_PACKS"));
    return folders;
  }

  namespace {
    const char kSep =
#if defined(_WIN32)
        '\\';
#else
        '/';
#endif

    std::vector<std::string> subfolders(const std::string& folder) {
      std::vector<std::string> out;
#if defined(_WIN32)
      WIN32_FIND_DATAA data;
      HANDLE h = FindFirstFileA((folder + "\\*").c_str(), &data);
      if (h == INVALID_HANDLE_VALUE)
        return out;
      do {
        std::string n = data.cFileName;
        if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && n != "." && n != "..")
          out.push_back(folder + kSep + n);
      } while (FindNextFileA(h, &data));
      FindClose(h);
#else
      DIR* dir = opendir(folder.c_str());
      if (!dir)
        return out;
      while (dirent* e = readdir(dir)) {
        std::string n = e->d_name;
        if (n == "." || n == "..")
          continue;
        std::string path = folder + kSep + n;
        struct stat st;
        if (stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode))
          out.push_back(path);
      }
      closedir(dir);
#endif
      std::sort(out.begin(), out.end());
      return out;
    }

    const char* osKey() {
#if defined(_WIN32)
      return "windows";
#elif defined(__APPLE__)
      return "macos";
#else
      return "linux";
#endif
    }

    bool validId(const std::string& id) {
      if (id.empty())
        return false;
      for (char c : id) {
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'))
          return false;
      }
      return true;
    }

    // Returns null (and a message) if the pack cannot be used by this host.
    Pack* readPack(const std::string& folder, const std::string& host, const std::string& host_version, std::string& why) {
      std::ifstream file(folder + kSep + "effect.json");
      if (!file) {
        why = "no effect.json";
        return nullptr;
      }
      json m;
      try {
        m = json::parse(file);
      }
      catch (const std::exception& e) {
        why = std::string("effect.json is not valid: ") + e.what();
        return nullptr;
      }
      try {
        std::unique_ptr<Pack> pack(new Pack());
        pack->id = m.at("id").get<std::string>();
        if (!validId(pack->id)) {
          why = "invalid id";
          return nullptr;
        }
        pack->name = m.value("name", pack->id);
        pack->title = m.value("title", pack->name);
        pack->description = m.value("description", "");
        pack->version = m.value("version", "0");
        if (m.value("format", 0) < 1 || m.value("format", 0) > 1) {
          why = "needs a newer pack format (" + std::to_string(m.value("format", 0)) + ")";
          return nullptr;
        }
        if (!m.count("hosts") || !m["hosts"].count(host)) {
          why = "does not support " + host;
          return nullptr;
        }
        std::string needed = m["hosts"][host].get<std::string>();
        if (compareVersions(needed, host_version) > 0) {
          why = "needs " + host + " " + needed + " or newer";
          return nullptr;
        }
        if (!m.count("library") || !m["library"].count(osKey())) {
          why = "no library for this system";
          return nullptr;
        }
        pack->folder = folder;
        pack->library_path = folder + kSep + m["library"][osKey()].get<std::string>();
        for (const json& p : m.at("params")) {
          if (p.at("id").get<std::string>() == "on")
            continue;   // the power switch belongs to the host
          Param param;
          param.id = p.at("id").get<std::string>();
          param.display = p.value("display", param.id);
          param.units = p.value("units", "");
          param.scale = p.value("scale", "kLinear");
          param.min = p.value("min", 0.0f);
          param.max = p.value("max", 1.0f);
          param.default_value = p.value("default", 0.0f);
          param.display_multiply = p.value("display_multiply", 1.0f);
          param.post_offset = p.value("post_offset", 0.0f);
          if (p.count("strings") && p["strings"].is_array())
            param.strings = p["strings"].get<std::vector<std::string>>();
          pack->params.push_back(param);
        }
        if (static_cast<int>(pack->params.size()) > kMaxPackParams) {
          why = "more than " + std::to_string(kMaxPackParams) + " parameters";
          return nullptr;
        }
        return pack.release();
      }
      catch (const std::exception& e) {
        why = std::string("effect.json is incomplete: ") + e.what();
        return nullptr;
      }
    }
  }

  const VialEffectApi* openLibrary(const std::string& path, std::string& error) {
#if defined(_WIN32)
    HMODULE lib = LoadLibraryA(path.c_str());
    if (!lib) {
      error = "cannot open the library (error " + std::to_string(GetLastError()) + ")";
      return nullptr;
    }
    VialEffectEntryFn entry = reinterpret_cast<VialEffectEntryFn>(GetProcAddress(lib, "vial_effect_entry"));
#else
    void* lib = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!lib) {
      const char* e = dlerror();
      error = std::string("cannot open the library: ") + (e ? e : "unknown error");
      return nullptr;
    }
    VialEffectEntryFn entry = reinterpret_cast<VialEffectEntryFn>(dlsym(lib, "vial_effect_entry"));
#endif
    if (!entry) {
      error = "the library has no vial_effect_entry";
      return nullptr;
    }
    const VialEffectApi* api = entry(VIAL_EFFECT_API_VERSION);
    if (!api || api->struct_size < sizeof(uint32_t) * 2 + sizeof(void*) * 5 || !api->create || !api->destroy ||
        !api->set_param || !api->process) {
      error = "the pack does not support this host's pack interface";
      return nullptr;
    }
    return api;
  }

  Registry& Registry::get() {
    static Registry registry;
    return registry;
  }

  void Registry::scan(const std::vector<std::string>& folders, const std::string& host, const std::string& host_version) {
    std::lock_guard<std::mutex> lock(mutex_);
    messages_.clear();
    std::map<std::string, Pack*> found;   // id -> pack (a user folder wins over the shared one: later folders replace)
    for (const std::string& folder : folders) {
      for (const std::string& sub : subfolders(folder)) {
        std::string why;
        Pack* pack = readPack(sub, host, host_version, why);
        std::string leaf = sub.substr(sub.find_last_of("/\\") + 1);
        if (!pack) {
          messages_.push_back("Effect pack '" + leaf + "' skipped: " + why);
          continue;
        }
        auto it = found.find(pack->id);
        if (it != found.end()) {
          messages_.push_back("Effect pack '" + pack->id + "' found twice; using " + sub);
          delete it->second;
        }
        found[pack->id] = pack;
      }
    }
    // Keep libraries that are already open for packs that did not change (a library stays loaded for the process).
    std::vector<Pack*> fresh(kPoolSize, nullptr);
    int next = 0;
    for (auto& entry : found) {
      if (next >= kPoolSize) {
        messages_.push_back("Effect pack '" + entry.first + "' skipped: only " + std::to_string(kPoolSize) + " packs can be used at once");
        delete entry.second;
        continue;
      }
      fresh[next++] = entry.second;
    }
    // Packs of an earlier scan are leaked on purpose: a running effect may still point at one.
    slots_ = fresh;
    ++generation_;
  }

  void Registry::loadLibraries() {
    std::vector<Pack*> packs;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      packs = slots_;
    }
    for (Pack* pack : packs) {
      if (!pack || pack->api.load())
        continue;
      std::string error;
      const VialEffectApi* api = openLibrary(pack->library_path, error);
      if (api)
        pack->api.store(api);
      else {
        pack->load_error = error;
        std::lock_guard<std::mutex> lock(mutex_);
        messages_.push_back("Effect pack '" + pack->id + "' could not be loaded: " + error);
      }
    }
  }

  void Registry::clearMissing() {
    std::lock_guard<std::mutex> lock(mutex_);
    missing_.assign(kPoolSize, "");
    stash_.clear();
  }

  int Registry::addMissing(const std::string& id) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (missing_.size() < static_cast<size_t>(kPoolSize))
      missing_.resize(kPoolSize);
    for (int k = 0; k < kPoolSize; ++k) {
      if (missing_[k] == id)
        return k;
    }
    for (int k = 0; k < kPoolSize; ++k) {
      if ((k >= static_cast<int>(slots_.size()) || !slots_[k]) && missing_[k].empty()) {
        missing_[k] = id;
        return k;
      }
    }
    return -1;
  }

  std::string Registry::missingId(int slot) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return slot >= 0 && slot < static_cast<int>(missing_.size()) ? missing_[slot] : std::string();
  }

  void Registry::stashMissing(const std::string& id, const std::string& controls_json, const std::string& modulations_json) {
    std::lock_guard<std::mutex> lock(mutex_);
    stash_[id] = std::make_pair(controls_json, modulations_json);
  }

  std::vector<std::string> Registry::missingIds() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::string> ids;
    for (const auto& entry : stash_)
      ids.push_back(entry.first);
    return ids;
  }

  bool Registry::stashed(const std::string& id, std::string& controls_json, std::string& modulations_json) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = stash_.find(id);
    if (it == stash_.end())
      return false;
    controls_json = it->second.first;
    modulations_json = it->second.second;
    return true;
  }

  const Pack* Registry::slot(int k) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return k >= 0 && k < static_cast<int>(slots_.size()) ? slots_[k] : nullptr;
  }

  int Registry::slotOf(const std::string& id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    for (size_t i = 0; i < slots_.size(); ++i) {
      if (slots_[i] && slots_[i]->id == id)
        return static_cast<int>(i);
    }
    return -1;
  }

  std::vector<std::string> Registry::messages() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return messages_;
  }
}
