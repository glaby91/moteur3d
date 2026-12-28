#pragma once
#include <QWidget>
#include <functional>
#include <memory>
namespace cse::warp::scene { class Runtime; }
namespace cse::warp::viewer {
class SceneInspector final : public QWidget {
public:
    SceneInspector(std::shared_ptr<scene::Runtime> runtime,std::function<void()> changed,QWidget* parent=nullptr);
private:
    struct Impl;
    std::shared_ptr<Impl> impl_;
};
}
