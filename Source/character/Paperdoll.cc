// Copyright (c) 2018-2027 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "Paperdoll.h"

#include <algorithm>
#include <chrono>
#include <future>
#include <system_error>
#include <unordered_set>
#include <utility>

#include "StaticActor.h"
#include "util/Logger.h"

namespace fs = std::filesystem;
using namespace std;
USING_NS_AX;

namespace requiem {

namespace {

constexpr char kPaperdollDir[] = "paperdoll";
// Each texture takes up to 10 MB. The ones in use don't count.
constexpr int kMaxUnusedLooks = 4;

// From bottom to top. The body is between the back and the front layers. Rings aren't drawn.
constexpr array kBackLayerOrder{
  Equipment::Type::CAPE, Equipment::Type::ARMOR, Equipment::Type::BOOTS,
  Equipment::Type::GAUNTLETS, Equipment::Type::HEADGEAR, Equipment::Type::WEAPON,
};
constexpr array kFrontLayerOrder{
  Equipment::Type::BOOTS, Equipment::Type::ARMOR, Equipment::Type::GAUNTLETS,
  Equipment::Type::CAPE, Equipment::Type::HEADGEAR, Equipment::Type::WEAPON,
};

const array<string, Equipment::Type::SIZE> kSlotNames{{
  "weapon", "headgear", "armor", "gauntlets", "boots", "cape", "ring",
}};

// What is worn in a slot. The paths are empty if there's no such layer.
struct Piece final {
  fs::path front;
  fs::path back;

  bool isEmpty() const { return front.empty() && back.empty(); }
};

bool hasFile(const fs::path& filePath) {
  error_code ec;
  return fs::exists(filePath, ec);
}

Piece findPiece(const fs::path& dir, const string& name) {
  Piece piece{dir / (name + ".png"), dir / (name + "_back.png")};
  for (fs::path* filePath : {&piece.front, &piece.back}) {
    if (!hasFile(*filePath)) {
      filePath->clear();
    }
  }
  return piece;
}

// Both have premultiplied alpha.
uint32_t blend(const uint32_t src, const uint32_t dst) {
  const uint32_t srcAlpha = src >> 24;
  if (srcAlpha == 255 || dst == 0) {
    return src;
  }

  uint32_t ret = 0;
  for (int shift = 0; shift < 32; shift += 8) {
    const uint32_t srcChannel = (src >> shift) & 0xff;
    const uint32_t dstChannel = (dst >> shift) & 0xff;
    ret |= std::min(255u, srcChannel + (dstChannel * (255 - srcAlpha) + 127) / 255) << shift;
  }
  return ret;
}

}  // namespace

Paperdoll& Paperdoll::the() {
  // Never destroyed: its textures can't be freed anymore once the renderer is gone.
  static Paperdoll* instance = new Paperdoll;
  return *instance;
}

shared_ptr<const Paperdoll::Look> Paperdoll::getLook(const fs::path& textureResDirPath,
                                                     const EquipmentSlots& equipmentSlots) {
  const auto spritesheet = Director::getInstance()->getTextureCache()->addImage(
      StaticActor::getSpritesheetFilePath(textureResDirPath).native());
  if (!spritesheet) {
    return nullptr;
  }

  vector<fs::path> layers = getLayers(textureResDirPath, equipmentSlots, *spritesheet);
  if (layers.empty()) {
    return nullptr;
  }

  const auto it = std::find_if(_looks.begin(), _looks.end(), [&layers](const auto& look) {
    return look->layers == layers;
  });
  if (it != _looks.end()) {
    _looks.splice(_looks.begin(), _looks, it);
    return _looks.front();
  }

  RefPtr<Texture2D> texture = createTexture(layers, *spritesheet);
  if (!texture) {
    return nullptr;
  }
  const auto look = make_shared<const Look>(Look{std::move(layers), std::move(texture)});
  _looks.push_front(look);
  evictUnusedLooks();
  return look;
}

vector<fs::path> Paperdoll::getLayers(const fs::path& textureResDirPath,
                                      const EquipmentSlots& equipmentSlots,
                                      const Texture2D& spritesheet) {
  const fs::path dir = textureResDirPath / kPaperdollDir;
  const fs::path base = dir / "base.png";
  if (!hasFile(base)) {
    return {};
  }

  const string characterName = StaticActor::getLastDirName(textureResDirPath);
  array<Piece, Equipment::Type::SIZE> pieces;
  unordered_set<Equipment::Type> slotsWithItems;
  for (const auto type : kFrontLayerOrder) {
    if (const auto equipment = equipmentSlots[type]) {
      pieces[type] = findPiece(equipment->getItemProfile().textureResDirPath / kPaperdollDir, characterName);
    }
    if (pieces[type].isEmpty()) {
      pieces[type] = findPiece(dir, kSlotNames[type]);
    } else {
      slotsWithItems.insert(type);
    }
  }

  while (!slotsWithItems.empty()) {
    vector<fs::path> layers;
    for (const auto type : kBackLayerOrder) {
      layers.push_back(pieces[type].back);
    }
    layers.push_back(base);
    for (const auto type : kFrontLayerOrder) {
      layers.push_back(pieces[type].front);
    }
    std::erase_if(layers, [](const fs::path& filePath) { return filePath.empty(); });

    loadLayers(layers, spritesheet);
    const auto isUsable = [this](const fs::path& filePath) { return filePath.empty() || _layers.at(filePath.native()); };
    if (std::all_of(layers.begin(), layers.end(), isUsable)) {
      return layers;
    }

    // Show the default pieces instead of the broken ones, and try again.
    const auto numBroken = std::erase_if(slotsWithItems, [&](const Equipment::Type type) {
      if (isUsable(pieces[type].front) && isUsable(pieces[type].back)) {
        return false;
      }
      pieces[type] = findPiece(dir, kSlotNames[type]);
      return true;
    });
    // Without one of its own layers, the character would have a hole.
    if (numBroken == 0) {
      return {};
    }
  }
  return {};
}

RefPtr<Texture2D> Paperdoll::createTexture(const vector<fs::path>& layers, const Texture2D& spritesheet) {
  const auto beginTime = chrono::steady_clock::now();

  const int width = spritesheet.getPixelsWide();
  const int height = spritesheet.getPixelsHigh();
  vector<uint32_t> pixels(static_cast<size_t>(width) * height);

  for (const auto& filePath : layers) {
    const auto& layer = _layers.at(filePath.native());
    const uint32_t* src = layer->pixels.data();
    for (const auto& span : layer->spans) {
      uint32_t* dst = pixels.data() + span.offset;
      for (uint32_t i = 0; i < span.length; i++) {
        dst[i] = blend(src[i], dst[i]);
      }
      src += span.length;
    }
  }

  RefPtr<Texture2D> texture = new Texture2D;
  texture->autorelease();
  if (!texture->initWithData(pixels.data(), pixels.size() * sizeof(uint32_t), backend::PixelFormat::RGBA8,
                             width, height, spritesheet.hasPremultipliedAlpha())) {
    VGLOG(LOG_ERR, "Failed to create a texture for the paperdoll.");
    return nullptr;
  }
  texture->setAliasTexParameters();  // disable texture antialiasing

  const chrono::duration<float, milli> elapsed = chrono::steady_clock::now() - beginTime;
  VGLOG(LOG_INFO, "Created a paperdoll texture from %zu layers in %.1f ms.", layers.size(), elapsed.count());
  return texture;
}

void Paperdoll::loadLayers(const vector<fs::path>& layers, const Texture2D& spritesheet) {
  const auto beginTime = chrono::steady_clock::now();

  // Decoding a png of this size takes a while, and a character may need a dozen of them at once.
  vector<pair<string, future<optional<Layer>>>> pendingLayers;
  for (const auto& filePath : layers) {
    if (!_layers.contains(filePath.native())) {
      // FileUtils may only look up paths on the main thread.
      pendingLayers.emplace_back(filePath.native(),
                                 std::async(launch::async, loadLayer,
                                            FileUtils::getInstance()->fullPathForFilename(filePath.native()),
                                            spritesheet.getPixelsWide(), spritesheet.getPixelsHigh()));
    }
  }
  if (pendingLayers.empty()) {
    return;
  }

  for (auto& [filePath, pendingLayer] : pendingLayers) {
    const auto& layer = _layers.emplace(filePath, pendingLayer.get()).first->second;
    if (!layer) {
      VGLOG(LOG_ERR, "Paperdoll layer [%s] has to be an RGBA image of %dx%d pixels.",
            filePath.c_str(), spritesheet.getPixelsWide(), spritesheet.getPixelsHigh());
    }
  }

  const chrono::duration<float, milli> elapsed = chrono::steady_clock::now() - beginTime;
  VGLOG(LOG_INFO, "Loaded %zu paperdoll layers in %.1f ms.", pendingLayers.size(), elapsed.count());
}

optional<Paperdoll::Layer> Paperdoll::loadLayer(const string& fullPath, const int width, const int height) {
  // This runs on a worker thread, where Image::initWithImageFile() may not be used: it looks up the path.
  const Data data = FileUtils::getInstance()->getDataFromFile(fullPath);
  if (data.isNull()) {
    return nullopt;
  }

  // This premultiplies the alpha, same as for any other texture.
  Image image;
  if (!image.initWithImageData(data.getBytes(), data.getSize()) || image.getPixelFormat() != backend::PixelFormat::RGBA8 ||
      image.getWidth() != width || image.getHeight() != height) {
    return nullopt;
  }

  Layer layer;
  const auto pixels = reinterpret_cast<const uint32_t*>(image.getData());
  const uint32_t* end = pixels + static_cast<size_t>(width) * height;
  for (const uint32_t* it = pixels; it != end;) {
    if (*it == 0) {
      ++it;
      continue;
    }
    const uint32_t* begin = it;
    while (it != end && *it != 0) {
      ++it;
    }
    layer.spans.push_back({static_cast<uint32_t>(begin - pixels), static_cast<uint32_t>(it - begin)});
    layer.pixels.insert(layer.pixels.end(), begin, it);
  }
  return layer;
}

void Paperdoll::evictUnusedLooks() {
  int numUnused = 0;
  std::erase_if(_looks, [&numUnused](const auto& look) {
    return look.use_count() == 1 && ++numUnused > kMaxUnusedLooks;
  });
}

}  // namespace requiem
