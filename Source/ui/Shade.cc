// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "Shade.h"

#include "Assets.h"
#include "Constants.h"

using namespace std;
using namespace requiem::assets;
USING_NS_AX;

namespace requiem {

Shade::Shade() : _imageView{ui::ImageView::create(string{kShade})} {
  const auto& winSize = Director::getInstance()->getWinSize();
  _imageView->setScale(winSize.width, winSize.height);
  _imageView->setAnchorPoint({0, 0});
  _imageView->runAction(FadeOut::create(kFadeOutSec));
}

void Shade::showText(const string& text) {
  auto scene = _imageView->getParent();
  if (!scene) {
    return;
  }

  const auto& winSize = Director::getInstance()->getWinSize();
  Label* label = Label::createWithTTF(text, string{kTitleFont}, kRegularFontSize);
  label->getFontAtlas()->setAliasTexParameters();
  label->setScale(2);
  label->setPosition(winSize.width / 2, winSize.height / 2);
  label->setCameraMask(_imageView->getCameraMask());
  label->setOpacity(0);
  label->runAction(FadeIn::create(kFadeInSec));
  scene->addChild(label, z_order::kShade + 1);
  _hasText = true;
}

}  // namespace requiem
