#include "facile/ui/widgets.hpp"

#include <cmath>
#include <iostream>
#include <string>
#include <vector>

using facile::ui::widgets::Kind;
using facile::ui::widgets::Node;
using facile::ui::widgets::Target;
using facile::ui::widgets::Widget;

namespace {

bool near(float a, float b) { return std::abs(a - b) < 1.0e-5F; }
bool check(bool cond, const char* name) {
  if (!cond) std::cerr << "widgets_layout_port_test: " << name << "\n";
  return cond;
}

Widget w(const std::string& label) {
  Widget out;
  out.label = label;
  out.x = 0.0F;
  out.y = 0.0F;
  out.w = 10.0F;
  out.h = 10.0F;
  out.enabled = true;
  out.kind = Kind::button();
  return out;
}

} // namespace

int main() {
  using namespace facile::ui::widgets;

  {
    std::vector<Widget> list{w("Play Selected World"), w("Create New World"), w("Back")};
    std::string err;
    auto [ok1, r1] = find(list, "back", &err);
    if (!check(ok1 && r1.label == "Back", "find exact")) return 1;
    auto [ok2, r2] = find(list, "create", &err);
    if (!check(ok2 && r2.label == "Create New World", "find partial")) return 1;
    auto [ok3, r3] = find(list, "world", &err);
    if (!check(!ok3, "find ambiguous")) return 1;
    auto [ok4, r4] = find(list, "options", &err);
    if (!check(!ok4, "find missing")) return 1;
  }

  {
    const auto slider = Kind::slider(0.25F, {4.0F, 142.0F});
    Widget fov = w("FOV: 70");
    fov.kind = slider;
    Widget done = w("Done");
    done.y = 30.0F;
    Widget done2 = w("Done");
    done2.y = 60.0F;
    std::vector<Widget> widgets{fov, w("Video Settings..."), done, done2};
    std::vector<Target> targets{
        Target{{0.0F, 0.0F, 10.0F, 10.0F}, slider},
        Target{{0.0F, 90.0F, 10.0F, 10.0F}, Kind::row()},
        Target{{0.0F, 100.0F, 10.0F, 10.0F}, Kind::row()},
    };
    Widget probe = w("Done");
    probe.x = -10000.0F;
    std::vector<Widget> with_probe;
    with_probe.push_back(probe);
    with_probe.insert(with_probe.end(), widgets.begin(), widgets.end());
    auto nodes = tree(with_probe, targets, std::array<float, 2>{400.0F, 200.0F});
    std::vector<std::string> ids;
    for (const auto& n : nodes) ids.push_back(n.id);
    const std::vector<std::string> expected{"fov", "video-settings", "done", "done-2", "row-0", "row-1"};
    if (!check(ids == expected, "tree ids")) return 1;
    if (!check(nodes[0].kind == slider, "tree kind carries value")) return 1;
    if (!check(!nodes[4].label.has_value(), "tree unlabeled target")) return 1;
    if (!check(slug("Music & Sounds...") == "music-sounds", "slug music")) return 1;
    if (!check(slug("Difficulty: Normal") == "difficulty", "slug difficulty")) return 1;
    if (!check(slug("Économie") == "économie", "slug unicode")) return 1;
  }

  {
    Target t{{10.0F, 20.0F, 30.0F, 40.0F}, Kind::button()};
    auto [cx, cy] = t.center();
    if (!check(near(cx, 25.0F) && near(cy, 40.0F), "target center")) return 1;
  }

  if (!check(std::string(Kind::button().name()) == "button", "kind button")) return 1;
  if (!check(std::string(Kind::slider(0, {0, 0}).name()) == "slider", "kind slider")) return 1;
  if (!check(std::string(Kind::field().name()) == "field", "kind field")) return 1;
  if (!check(std::string(Kind::row().name()) == "row", "kind row")) return 1;
  if (!check(std::string(Kind::slot().name()) == "slot", "kind slot")) return 1;
  if (!check(std::string(Kind::tab(true).name()) == "tab", "kind tab")) return 1;

  std::cout << "ok\n";
  return 0;
}
