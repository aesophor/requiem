// Copyright (c) 2018-2027 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_CHARACTER_PAPERDOLL_H_
#define REQUIEM_CHARACTER_PAPERDOLL_H_

#include <array>
#include <cstdint>
#include <filesystem>
#include <list>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include <axmol.h>

#include "item/Equipment.h"

namespace requiem {

// Makes the equipment of a character visible.
//
// Instead of drawing one more sprite per equipment slot, the spritesheet of the character is
// put together again from layers which all have its size and its frames:
//
//   Texture/character/sorin/paperdoll/base.png              the body without any equipment
//   Texture/character/sorin/paperdoll/cape.png              what it wears in a slot by default...
//   Texture/character/sorin/paperdoll/cape_back.png         ...and the part of it behind the body
//   Texture/item/equipment/royal_cape/paperdoll/sorin.png   what an item looks like on this character
//   Texture/item/equipment/royal_cape/paperdoll/sorin_back.png
//
// Only base.png is required. A slot which is empty, or whose item has no layers for this
// character, shows the default piece.
class Paperdoll final {
 public:
  using EquipmentSlots = std::array<Equipment*, Equipment::Type::SIZE>;

  // Same frames as in the spritesheet of the character.
  struct Look final {
    std::vector<std::filesystem::path> layers;  // from bottom to top
    ax::RefPtr<ax::Texture2D> texture;
  };

  static Paperdoll& the();

  // @return nullptr if the character looks the same as in its own spritesheet
  std::shared_ptr<const Look> getLook(const std::filesystem::path& textureResDirPath,
                                      const EquipmentSlots& equipmentSlots);

 private:
  // An image without its transparent pixels, which are most of a spritesheet.
  struct Layer final {
    struct Span final {
      uint32_t offset;
      uint32_t length;
    };

    std::vector<Span> spans;
    std::vector<uint32_t> pixels;  // RGBA8 with premultiplied alpha
  };

  Paperdoll() = default;

  std::vector<std::filesystem::path> getLayers(const std::filesystem::path& textureResDirPath,
                                               const EquipmentSlots& equipmentSlots,
                                               const ax::Texture2D& spritesheet);
  ax::RefPtr<ax::Texture2D> createTexture(const std::vector<std::filesystem::path>& layers,
                                          const ax::Texture2D& spritesheet);
  // Each file is loaded only once, and a layer that doesn't fit the spritesheet is logged only once.
  void loadLayers(const std::vector<std::filesystem::path>& layers, const ax::Texture2D& spritesheet);
  static std::optional<Layer> loadLayer(const std::string& fullPath, int width, int height);
  void evictUnusedLooks();

  std::unordered_map<std::string, std::optional<Layer>> _layers;  // nullopt if the file is broken
  std::list<std::shared_ptr<const Look>> _looks;  // the most recently used one is the first
};

}  // namespace requiem

#endif  // REQUIEM_CHARACTER_PAPERDOLL_H_
