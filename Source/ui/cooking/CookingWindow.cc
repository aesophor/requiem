// Copyright (c) 2027 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "CookingWindow.h"

#include "Assets.h"
#include "character/Player.h"
#include "input/InputManager.h"
#include "scene/GameScene.h"
#include "scene/SceneManager.h"
#include "ui/Colorscheme.h"
#include "util/AxUtil.h"
#include "util/StringUtil.h"

using namespace std;
using namespace requiem::assets;
USING_NS_AX;

namespace requiem {

namespace {

const string kCookingBg = kUIDir / "cooking_bg.png";

constexpr float kMarginX = 20.0f;
constexpr float kMarginY = 35.0f;

constexpr int kVisibleRecipeCount = 5;
constexpr float kListWidth = 290.0f;
constexpr float kListItemGapHeight = 25.0f;
constexpr float kContentY = 15.0f;  // right below the title, since there are no tabs
const Vec2 kListViewPos{5, kContentY - 5};

constexpr float kTextX = 10.0f;
constexpr float kHintLabelY = kContentY - 110.0f;
constexpr float kDescLabelY = kContentY - 137.0f;
constexpr float kIngredientLabelY = kContentY - 182.0f;
constexpr float kIngredientLabelGapX = 140.0f;
constexpr float kIngredientLabelGapY = 15.0f;
constexpr int kIngredientColumnCount = 2;
constexpr int kMaxIngredientCount = 4;

Player& getPlayer() {
  return *SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager()->getPlayer();
}

Label* createLabel(const Vec2& pos) {
  Label* label = Label::createWithTTF("", string{kRegularFont}, kRegularFontSize);
  label->getFontAtlas()->setAliasTexParameters();
  label->setAnchorPoint({0, 1});
  label->setPosition(pos);
  return label;
}

}  // namespace

CookingWindow::CookingWindow()
    : Window{},
      _contentBackground{ui::ImageView::create(kCookingBg)},
      _hintLabel{createLabel({kTextX, kHintLabelY})},
      _descLabel{createLabel({kTextX, kDescLabelY})} {
  setTitle("Cooking");

  const Size& bgSize = _contentBackground->getContentSize();
  resize(bgSize.width + kMarginX, bgSize.height + kMarginY);

  _contentBackground->setAnchorPoint({0, 1});
  _contentBackground->setPosition({0, kContentY});
  ax_util::setAliasTexParameters(_contentBackground);
  _contentLayout->setLayoutType(ui::Layout::Type::ABSOLUTE);
  _contentLayout->addChild(_contentBackground);

  // The hint takes the place of the last row.
  const bool hasUnknownRecipes = _cookbook.getKnownRecipes().size() < _cookbook.getRecipes().size();
  _recipeListView = std::make_unique<RecipeListView>(kVisibleRecipeCount - (hasUnknownRecipes ? 1 : 0));
  _recipeListView->getLayout()->setPosition(kListViewPos);
  _contentLayout->addChild(_recipeListView->getLayout());

  if (hasUnknownRecipes) {
    _hintLabel->setString("More recipes: make friends in town.");
    _hintLabel->setTextColor(colorscheme::kGrey);
  }
  _contentLayout->addChild(_hintLabel);

  _descLabel->setWidth(bgSize.width - kTextX * 2);
  _descLabel->enableWrap(true);
  _contentLayout->addChild(_descLabel);

  for (int i = 0; i < kMaxIngredientCount; i++) {
    _ingredientLabels.push_back(createLabel({
        kTextX + i % kIngredientColumnCount * kIngredientLabelGapX,
        kIngredientLabelY - i / kIngredientColumnCount * kIngredientLabelGapY}));
    _contentLayout->addChild(_ingredientLabels.back());
  }

  refreshList();
}

void CookingWindow::handleInput() {
  if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_UP_ARROW)) {
    _recipeListView->selectUp();
    refreshDetails();
  } else if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_DOWN_ARROW)) {
    _recipeListView->selectDown();
    refreshDetails();
  } else if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_ENTER)) {
    confirm();
  }
}

void CookingWindow::setVisible(bool visible) {
  auto controlHints = SceneManager::the().getCurrentScene<GameScene>()->getControlHints();
  if (!isVisible() && visible) {
    controlHints->pushProfile(ControlHints::Profile::COOKING);
  } else if (isVisible() && !visible) {
    controlHints->popProfile();
  }

  Window::setVisible(visible);
}

void CookingWindow::confirm() {
  const Cookbook::Recipe* recipe = getSelectedRecipe();
  if (!recipe) {
    return;
  }

  if (!Cookbook::cook(*recipe, getPlayer())) {
    _descLabel->setString("You don't have everything for this yet.");
    _descLabel->setTextColor(colorscheme::kLightRed);
    return;
  }
  refreshList();
}

void CookingWindow::refreshList() {
  _recipeListView->setObjects(_cookbook.getKnownRecipes());
  refreshDetails();
}

void CookingWindow::refreshDetails() {
  const Cookbook::Recipe* recipe = getSelectedRecipe();
  _descLabel->setString(recipe ? recipe->result->getDesc() : "You don't know any recipes yet.");
  _descLabel->setTextColor(recipe ? colorscheme::kWhite : colorscheme::kGrey);

  for (size_t i = 0; i < _ingredientLabels.size(); i++) {
    Label* label = _ingredientLabels[i];
    if (!recipe || i >= recipe->ingredients.size()) {
      label->setString("");
      continue;
    }

    const auto& [ingredient, needed] = recipe->ingredients[i];
    const int owned = getPlayer().getItemAmount(ingredient->getItemProfile().jsonFilePath);
    label->setString(string_util::format("%s %d/%d", ingredient->getName().c_str(), owned, needed));
    label->setTextColor(owned >= needed ? colorscheme::kWhite : colorscheme::kLightRed);
  }
}

CookingWindow::RecipeListView::RecipeListView(const int visibleItemCount)
    : ListView<const Cookbook::Recipe*>{visibleItemCount, kListWidth, kListItemGapHeight * visibleItemCount - 5,
                                        kListItemGapHeight, kItemRegular, kItemHighlighted} {
  _setObjectCallback = [](ListViewItem* listViewItem, const Cookbook::Recipe* recipe) {
    listViewItem->getIcon()->loadTexture(recipe->result->getIconPath().native());
    ax_util::setAliasTexParameters(listViewItem->getIcon());

    Label* label = listViewItem->getLabel();
    label->setString(Notifications::toItemText(recipe->result->getName(), recipe->amount));
    label->setTextColor(Cookbook::hasIngredients(*recipe, getPlayer()) ? colorscheme::kWhite : colorscheme::kGrey);
  };
}

}  // namespace requiem
