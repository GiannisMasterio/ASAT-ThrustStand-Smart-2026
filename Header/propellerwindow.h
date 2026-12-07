#ifndef PROPELLERWINDOW_H
#define PROPELLERWINDOW_H

#include <QWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QComboBox>
#include <QPushButton>
#include <QLabel>
#include <QCheckBox>
#include <QMap>
#include "backendhandler.h"
#include "graphcontainer.h"

struct PropellerData {
    double thrust = 0.0;
    double rpm = 0.0;
    double current = 0.0;
    double voltage = 0.0;
    double throttle = 0.0;
    double power = 0.0;
    double shaft_power = 0.0;
    double torque = 0.0;
    double airspeed = 0.0;
    double efficiency = 0.0;
    double advance_ratio = 0.0;
};

class PropellerWindow : public QWidget {
    Q_OBJECT

public:
    explicit PropellerWindow(BackendHandler* backend, QWidget* parent = nullptr);
    ~PropellerWindow();

private slots:
    void loadLogData();
    void loadApcReference();
    void exportGraphs();
    void updateHeaders();
    void exportAllGraphs();

private:
    BackendHandler* backend_handler;

    // UI Elements
    QComboBox* propellerBox = nullptr;
    QComboBox* modeBox = nullptr;
    QCheckBox* compareAllBox = nullptr;

    struct GraphGroup {
        QComboBox* x_sel;
        QComboBox* y_sel;
        GraphContainer* graph;
    };
    QList<GraphGroup*> groups;

    // Data buffers
    QVector<PropellerData> currentMeanData;
    QMap<int, QVector<PropellerData>> apcByRpm;
    QMap<QString, QVector<PropellerData>> allPropsData;
    QString loadedApcName = "APC";

    // Helper functions
    void setupUI();
    void updateModeOptions();
    double extractPropDiameterMeters(const QString& propName) const;

    void autoLoadApcForPropeller(const QString& propName);
    void autoLoadLogForPropeller(const QString& propName);
    void loadLogFromFile(const QString& filepath, const QString& targetProp);
    void loadAllLogsFromFolder();

    QVector<PropellerData> calculateMeanValues(const QVector<LogEntry>& rawEntries,
        double rpm_bin_step = 200.0,
        double vel_bin_step = 0.0,
        int min_samples = 5);
    QMap<int, QVector<PropellerData>> parseApcReferenceData(const QString& filepath);
    QMap<int, QVector<PropellerData>> parseApcCsv(const QString& filepath);
    void refreshPlots();
};

#endif // PROPELLERWINDOW_H