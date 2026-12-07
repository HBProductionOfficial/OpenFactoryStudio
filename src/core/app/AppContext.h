#pragma once

#include "core/CoreExport.h"

#include <QHash>
#include <QObject>

namespace OFS {

class ActionRegistry;
class Config;
class ControlRegistry;
class EngineManager;
class History;
class KeptItems;
class TaskList;
class ShortcutSettings;
class ThemeManager;

class OFS_CORE_EXPORT AppContext : public QObject
{
    Q_OBJECT

public:
    explicit AppContext(QObject* parent = nullptr);
    ~AppContext() override;

    static AppContext* instance();

    void loadSettings();
    static double interfaceScaleFactor(const QString& configPath);
    bool saveSettings(QString* error = nullptr) const;
    void applySettings();

    void initializeEngines(const QStringList& engineSearchDirs = {});

    Config& config() const { return *m_config; }
    ShortcutSettings& shortcuts() const { return *m_shortcuts; }
    History& history() const { return *m_history; }
    KeptItems& keptItems() const { return *m_keptItems; }
    TaskList& tasks() const { return *m_tasks; }
    ActionRegistry& actions() const { return *m_actions; }
    ControlRegistry& controls() const { return *m_controls; }
    EngineManager& engines() const { return *m_engines; }
    ThemeManager& theme() const { return *m_theme; }

    // <userDir>/<engine>_config.xml over <dataDir>/engines/<engine>/config.xml, loaded on first use.
    Config& engineConfig(const QString& engine) const;

private:
    Config* m_config;
    ShortcutSettings* m_shortcuts;
    History* m_history;
    KeptItems* m_keptItems;
    TaskList* m_tasks;
    ActionRegistry* m_actions;
    ControlRegistry* m_controls;
    EngineManager* m_engines;
    ThemeManager* m_theme;
    mutable QHash<QString, Config*> m_engineConfigs;
};

} // namespace OFS
