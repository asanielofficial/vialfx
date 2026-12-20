// Vial effect packs: finds, validates and loads packs (format 1). Host-independent (no JUCE, no Vital types).
// Licensed under GPL-3.0-or-later.
#pragma once

#include "../sdk/vial_effect.h"

#include <atomic>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace vial_packs {

  constexpr int kPoolSize = 7;         // packs that can be in use at once (the generic pack effects of the host)
  constexpr int kMaxPackParams = 16;

  struct Param {
    std::string id, display, units, scale = "kLinear";
    float min = 0.0f, max = 1.0f, default_value = 0.0f, display_multiply = 1.0f, post_offset = 0.0f;
    std::vector<std::string> strings;   // labels of an indexed (switch / menu) parameter
  };

  struct Pack {
    std::string id, name, title, description, version, folder, library_path;
    std::vector<Param> params;
    // Set after the library is opened (on the worker thread): the entry table, or null while loading / on failure.
    std::atomic<const VialEffectApi*> api{nullptr};
    std::string load_error;
  };

  // Compares "1.7" style versions: <0, 0, >0.
  int compareVersions(const std::string& a, const std::string& b);

  // Where packs are looked for: the shared and the user folder of this OS (spec section 6), plus `custom` if not empty.
  std::vector<std::string> defaultFolders(const std::string& custom = "");

  class Registry {
    public:
      static Registry& get();

      // Reads the effect.json of every pack folder in `folders` (cheap, synchronous). `host` is "vialfx" or "vialsynth".
      // A pack that cannot be used is skipped and a message is kept (messages()). Packs fill the pool slots in the order
      // of their ids, so a slot never depends on install order. Libraries are NOT opened here.
      void scan(const std::vector<std::string>& folders, const std::string& host, const std::string& host_version);

      // Opens the libraries of all scanned packs. Call on a worker thread. Safe to call again after scan().
      void loadLibraries();

      // The pack in pool slot k (0..kPoolSize-1), or null.
      const Pack* slot(int k) const;
      int slotOf(const std::string& id) const;        // -1 if not installed
      std::vector<std::string> messages() const;      // problems found by the last scan / load, for the host to show
      // Packs that a loaded preset needs and that are not installed. Such an effect sits in a free pool slot, is bypassed and
      // shows "missing: <id>"; what the preset says about it is kept (stash) and written back when the preset is saved.
      void clearMissing();
      int addMissing(const std::string& id);                      // returns the free slot used, or -1 if there is none
      std::string missingId(int slot) const;                      // empty if the slot is not a missing pack
      void stashMissing(const std::string& id, const std::string& controls_json, const std::string& modulations_json);
      std::vector<std::string> missingIds() const;
      bool stashed(const std::string& id, std::string& controls_json, std::string& modulations_json) const;

      int generation() const { return generation_.load(); }   // increases with every scan

    private:
      mutable std::mutex mutex_;
      std::vector<Pack*> slots_;                      // kPoolSize entries, owned (packs are kept for the process lifetime)
      std::vector<std::string> messages_;
      std::vector<std::string> missing_;                // per slot: the id of a missing pack, or empty
      std::map<std::string, std::pair<std::string, std::string>> stash_;
      std::atomic<int> generation_{0};
  };

  // Opens one library and returns its entry table (null with `error` set on failure).
  const VialEffectApi* openLibrary(const std::string& path, std::string& error);
}
