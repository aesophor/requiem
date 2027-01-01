// Copyright (c) 2027 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_UI_COOKING_COOKING_WINDOW_H_
#define REQUIEM_UI_COOKING_COOKING_WINDOW_H_

#include <memory>
#include <vector>

#include <axmol.h>
#include <2d/Label.h>
#include <ui/UIImageView.h>

#include "gameplay/Cookbook.h"
#include "ui/ListView.h"
#include "ui/Window.h"

namespace requiem {

// Shows the recipes the player knows, and cooks them with what the player carries.
// Push it with WindowManager::push(). ESC closes it.
class CookingWindow final : public Window {
 public:
  CookingWindow();
  virtual ~CookingWindow() override = default;

  virtual void update(const float) override {}  // Window
  virtual void handleInput() override;  // Window
  virtual void setVisible(bool visible) override;  // Window

  inline const Cookbook& getCookbook() const { return _cookbook; }
  inline const Cookbook::Recipe* getSelectedRecipe() const { return _recipeListView->getSelectedObject(); }

 private:
  class RecipeListView final : public ListView<const Cookbook::Recipe*> {
   public:
    explicit RecipeListView(int visibleItemCount);
    virtual ~RecipeListView() override = default;

    virtual void confirm() override {}  // ListView<const Recipe*>, see CookingWindow::confirm()
  };

  void confirm();
  void refreshList();
  void refreshDetails();

  const Cookbook _cookbook;
  ax::ui::ImageView* _contentBackground;
  std::unique_ptr<RecipeListView> _recipeListView;
  ax::Label* _hintLabel;
  ax::Label* _descLabel;
  std::vector<ax::Label*> _ingredientLabels;
};

}  // namespace requiem

#endif  // REQUIEM_UI_COOKING_COOKING_WINDOW_H_
