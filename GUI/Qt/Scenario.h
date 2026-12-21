#pragma once
#include <QMainWindow>
#include <QPainter>
#include <functional>
#include <memory>
#include <map>
#include "UComponentGuiContext.h"

namespace scenarios {
using Illustration = std::function<void(QPainter&,QRectF)>;
struct ScenarioDescriptor {
    QString id, title, description;
    Illustration draw;
    QString englishTitle;
};
struct ScenarioContext {
    QString config;
    std::function<void(QString)> switchTo;
    std::function<void()> exit;
    UComponentGuiContext component;
};
class IScenario {
public:
    virtual ~IScenario() = default;
    virtual QMainWindow* mainWindow() = 0;
    virtual bool activate(const ScenarioContext&) = 0;
    virtual void suspend() = 0;
    virtual bool canExit() = 0;
};
}
