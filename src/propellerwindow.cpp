#include "PropellerWindow.h"
#include "Constants.h"
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QDir>
#include <QTextStream>
#include <QRegularExpression>
#include <QSet>
#include <QtMath>
#include <algorithm>
#include <QPdfWriter>
#include <QPainter>
#include <QPageSize>
#include <QPageLayout>
#include <QDesktopServices>
#include <QUrl>
#include <QMessageBox>
#include <tuple>

PropellerWindow::PropellerWindow(BackendHandler* backend, QWidget* parent)
    : QWidget(parent, Qt::Window), backend_handler(backend)
{
    setObjectName("ModernDialog");
    setWindowTitle("Propeller Data Analysis & APC Comparison");
    setWindowIcon(QIcon(ICONPATH));
    setFixedSize(1600, 800);
    setWindowModality(Qt::ApplicationModal);
    setAttribute(Qt::WA_DeleteOnClose);
    setAttribute(Qt::WA_StyledBackground, true);
    setStyleSheet(DIALOG_STYLE);

    setupUI();
}

PropellerWindow::~PropellerWindow() {
    qDeleteAll(groups);
    groups.clear();
}

void PropellerWindow::setupUI() {
    QVBoxLayout* main_layout = new QVBoxLayout(this);
    main_layout->setContentsMargins(30, 24, 30, 24);
    main_layout->setSpacing(18);

    auto makeSectionLabel = [this](const QString& text) {
        QLabel* l = new QLabel(text, this);
        l->setObjectName("SectionLabel");
        QFont f("Segoe UI", 10, QFont::DemiBold);
        f.setLetterSpacing(QFont::AbsoluteSpacing, 2);
        l->setFont(f);
        return l;
        };

    // --- Top Row: Propeller, Analysis Mode, Compare All ---
    QHBoxLayout* top_row = new QHBoxLayout();
    QLabel* prop_label = makeSectionLabel("SELECTED PROPELLER");

    propellerBox = new QComboBox(this);
    propellerBox->setEditable(true);
    propellerBox->setFixedWidth(280);
    propellerBox->setMinimumHeight(40);
    for (const auto& prop : backend_handler->cfg.propeller_list) {
        propellerBox->addItem(prop);
    }

    int propeller_idx = propellerBox->findText(backend_handler->cfg.propeller_name);
    if (propeller_idx != -1) propellerBox->setCurrentIndex(propeller_idx);
    else propellerBox->setCurrentText(backend_handler->cfg.propeller_name);

    QLabel* mode_label = makeSectionLabel("ANALYSIS MODE");
    modeBox = new QComboBox(this);
    modeBox->setFixedWidth(210);
    modeBox->setMinimumHeight(40);
    modeBox->addItem("Static (0 m/s)", "STATIC");

    compareAllBox = new QCheckBox("Compare All Propellers", this);
    compareAllBox->setCursor(Qt::PointingHandCursor);

    top_row->addStretch();
    top_row->addWidget(prop_label);
    top_row->addSpacing(14);
    top_row->addWidget(propellerBox);
    top_row->addSpacing(32);
    top_row->addWidget(mode_label);
    top_row->addSpacing(14);
    top_row->addWidget(modeBox);
    top_row->addSpacing(28);
    top_row->addWidget(compareAllBox);
    top_row->addStretch();
    main_layout->addLayout(top_row);

    // --- Γραφήματα ---
    QHBoxLayout* graphs_layout = new QHBoxLayout();
    graphs_layout->setSpacing(24);
    QStringList log_params = {
        "RPM", "Airspeed (m/s)", "Advance Ratio (J)",
        "Thrust (N)", "Power (Shaft) (W)", "Power (W)",
        "Efficiency", "Torque (N*m)", "Voltage (V)", "Current (A)", "Throttle(%)"
    };

    auto createGraphColumn = [&](QString defaultX, QString defaultY) {
        QVBoxLayout* col = new QVBoxLayout();
        col->setSpacing(12);

        GraphGroup* g = new GraphGroup();
        g->x_sel = new QComboBox();
        g->y_sel = new QComboBox();
        g->x_sel->addItems(log_params);
        g->y_sel->addItems(log_params);
        g->x_sel->setMinimumWidth(175);
        g->y_sel->setMinimumWidth(175);
        g->x_sel->setCurrentText(defaultX);
        g->y_sel->setCurrentText(defaultY);

        g->graph = new GraphContainer("", "", this);
        groups.append(g);

        QHBoxLayout* selectors = new QHBoxLayout();
        selectors->setSpacing(8);
        selectors->addStretch();
        selectors->addWidget(makeSectionLabel("X"));
        selectors->addWidget(g->x_sel);
        selectors->addSpacing(20);
        selectors->addWidget(makeSectionLabel("Y"));
        selectors->addWidget(g->y_sel);
        selectors->addStretch();

        connect(g->x_sel, &QComboBox::currentTextChanged, this, &PropellerWindow::updateHeaders);
        connect(g->y_sel, &QComboBox::currentTextChanged, this, &PropellerWindow::updateHeaders);

        col->addLayout(selectors);
        col->addWidget(g->graph, 1);
        return col;
        };

    graphs_layout->addLayout(createGraphColumn("RPM", "Thrust (N)"), 1);
    graphs_layout->addLayout(createGraphColumn("RPM", "Power (Shaft) (W)"), 1);
    main_layout->addLayout(graphs_layout, 1);

    // --- Footer ---
    QHBoxLayout* footer = new QHBoxLayout();
    footer->setSpacing(16);
    QPushButton* btn_export = new QPushButton("Export Graphs", this);
    QPushButton* btn_apc = new QPushButton("Load APC Reference", this);
    QPushButton* btn_load = new QPushButton("Load Log Data", this);
    QPushButton* btn_export_all = new QPushButton("Export All (Report)", this);

    for (auto btn : { btn_export, btn_apc, btn_load,btn_export_all }) {
        btn->setFixedSize(210, 46);
        btn->setCursor(Qt::PointingHandCursor);
    }
    btn_load->setObjectName("PrimaryButton");

    footer->addStretch();
    footer->addWidget(btn_export);
    footer->addWidget(btn_export_all);
    footer->addWidget(btn_apc);
    footer->addWidget(btn_load);
    footer->addStretch();
    main_layout->addLayout(footer);

    // --- Signals & Slots ---
    connect(compareAllBox, &QCheckBox::toggled, this, [this](bool checked) {
        propellerBox->setEnabled(!checked);
        if (checked) loadAllLogsFromFolder();
        updateModeOptions();
        updateHeaders();
        });

    connect(btn_load, &QPushButton::clicked, this, &PropellerWindow::loadLogData);
    connect(btn_apc, &QPushButton::clicked, this, &PropellerWindow::loadApcReference);
    connect(btn_export, &QPushButton::clicked, this, &PropellerWindow::exportGraphs);
    connect(btn_export_all, &QPushButton::clicked, this, &PropellerWindow::exportAllGraphs);

    connect(modeBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() {
        QString modeKey = modeBox->currentData().toString();
        QString targetX;
        if (modeKey == "STATIC")             targetX = "RPM";
        else if (modeKey.startsWith("RPM:")) targetX = "Airspeed (m/s)";
        else if (modeKey.startsWith("VEL:")) targetX = "Current (A)";
        else if (modeKey == "ALL") {
            targetX = "Advance Ratio (J)";
            if (!groups.isEmpty()) {
                groups[0]->y_sel->blockSignals(true);
                groups[0]->y_sel->setCurrentText("Efficiency");
                groups[0]->y_sel->blockSignals(false);
            }
        }

        if (!targetX.isEmpty()) {
            for (auto g : groups) {
                g->x_sel->blockSignals(true);
                g->x_sel->setCurrentText(targetX);
                g->x_sel->blockSignals(false);
            }
        }
        updateHeaders();
        });

    connect(propellerBox, &QComboBox::currentTextChanged, this, [this](const QString& prop) {
        autoLoadLogForPropeller(prop);
        autoLoadApcForPropeller(prop);
        updateModeOptions();
        updateHeaders();
        });

    // --- Αρχική φόρτωση ---
    autoLoadLogForPropeller(propellerBox->currentText());
    autoLoadApcForPropeller(propellerBox->currentText());
    updateModeOptions();
    updateHeaders();
}

void PropellerWindow::updateHeaders() {
    for (auto g : groups) {
        g->graph->setTitle(QString("%1 VS %2").arg(g->y_sel->currentText(), g->x_sel->currentText()));
        g->graph->setAxisLabels(g->x_sel->currentText(), g->y_sel->currentText());
    }
    refreshPlots();
}

void PropellerWindow::loadLogData() {
    backend_handler->playAudio(backend_handler->audio_click_sfx_volume, "MainClick");

    QString initialPath = QCoreApplication::applicationDirPath() + "/Logs";
    if (!QDir(initialPath).exists()) {
        initialPath = QDir::currentPath() + "/Logs";
    }

    QString filepath = QFileDialog::getOpenFileName(
        this, "Select Log Data CSV", initialPath,
        "CSV Files (*.csv);;Text Files (*.txt);;All Files (*.*)"
    );
    if (filepath.isEmpty()) return;

    // Όταν ο χρήστης διαλέγει χειροκίνητα αρχείο, φορτώνουμε όλες τις γραμμές του (targetProp = "")
    loadLogFromFile(filepath, "");

    if (apcByRpm.isEmpty()) {
        autoLoadApcForPropeller(QFileInfo(filepath).baseName());
    }
    updateModeOptions();
    updateHeaders();
}

void PropellerWindow::autoLoadLogForPropeller(const QString& propName) {
    currentMeanData.clear();
    QString clean = propName.trimmed();
    if (clean.isEmpty()) return;

    QString safeFileName = clean;
    safeFileName.replace(QRegularExpression(R"([\\/:*?"<>|])"), "_");

    static const QRegularExpression sizeRe(R"(\d+(?:\.\d+)?x\d+(?:\.\d+)?)",
        QRegularExpression::CaseInsensitiveOption);
    QRegularExpressionMatch m = sizeRe.match(clean);
    QString propSize = m.hasMatch() ? m.captured(0) : "";

    QStringList candidateDirs = {
        backend_handler->log_directory,
        QCoreApplication::applicationDirPath() + "/Logs",
        QDir::currentPath() + "/Logs"
    };

    for (const QString& dirPath : candidateDirs) {
        QDir dir(dirPath);
        if (!dir.exists()) continue;

        // 1η προτεραιότητα: ακριβές όνομα (π.χ. "12x10 APC.csv")
        QString exactPath = dir.filePath(safeFileName + ".csv");
        if (QFile::exists(exactPath)) {
            loadLogFromFile(exactPath, "");
            return;
        }

        // 2η προτεραιότητα: ταίριασμα μεγέθους (π.χ. "11x10.csv")
        if (!propSize.isEmpty()) {
            for (const QString& f : dir.entryList({ "*.csv" }, QDir::Files)) {
                QRegularExpressionMatch fm = sizeRe.match(f);
                if (fm.hasMatch() && fm.captured(0).compare(propSize, Qt::CaseInsensitive) == 0) {
                    loadLogFromFile(dir.filePath(f), "");
                    return;
                }
            }
        }
    }
}

void PropellerWindow::loadLogFromFile(const QString& filepath, const QString& targetProp) {
    currentMeanData.clear();
    QFile file(filepath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        qWarning() << "Could not open log file:" << filepath;
        return;
    }

    QTextStream in(&file);
    if (in.atEnd()) return;

    // 1. Αυτόματη ανίχνευση διαχωριστικού (';' για ελληνικό Excel, ',' για αγγλικό) & στηλών
    QString headerLine = in.readLine().trimmed();
    headerLine.remove(QChar(0xFEFF)); // UTF-8 BOM
    QChar delim = headerLine.contains(';') ? ';' : ',';
    QStringList headers = headerLine.split(delim);

    int idxThrust = -1, idxTorque = -1, idxVolt = -1, idxCurr = -1;
    int idxRpm = -1, idxThrot = -1, idxPower = -1, idxProp = -1, idxAoa = -1, idxVel = -1;
    bool isPreAveraged = false;

    for (int i = 0; i < headers.size(); ++i) {
        QString h = headers[i].trimmed().toLower();
        if (h.contains("thrust")) idxThrust = i;
        else if (h.contains("torque")) idxTorque = i;
        else if (h.contains("volt")) idxVolt = i;
        else if (h.contains("curr")) idxCurr = i;
        else if (h == "rpm" || h.contains("rpm")) idxRpm = i;
        else if (h.contains("throt")) idxThrot = i;
        else if (h.contains("power")) idxPower = i;
        else if (h.contains("prop")) idxProp = i;
        else if (h.contains("aoa")) idxAoa = i;
        else if (h.contains("airspeed") || h.contains("vel")) idxVel = i;
        else if (h == "target") isPreAveraged = true;
    }

    // 2. Ανάγνωση γραμμών
    QVector<LogEntry> entries;
    while (!in.atEnd()) {
        QString line = in.readLine().trimmed();
        if (line.isEmpty()) continue;

        QStringList parts = line.split(delim);
        auto getVal = [&](int idx) -> double {
            if (idx < 0 || idx >= parts.size()) return 0.0;
            QString s = parts[idx].trimmed();
            if (delim == ';') s.replace(',', '.'); // ελληνικό δεκαδικό κόμμα -> τελεία
            return s.toDouble();
            };

        if (idxProp >= 0 && idxProp < parts.size() && !targetProp.isEmpty()) {
            if (parts[idxProp].trimmed() != targetProp) continue;
        }

        LogEntry e;
        e.thrust = getVal(idxThrust);
        e.torque = getVal(idxTorque);
        e.voltage = getVal(idxVolt);
        e.current = getVal(idxCurr);
        e.rpm = getVal(idxRpm);
        e.throttle = getVal(idxThrot);
        e.power = getVal(idxPower);
        e.aoa = getVal(idxAoa);
        e.airspeed = getVal(idxVel);

        if (e.rpm > 0.0) entries.append(e);
    }
    file.close();

    if (entries.isEmpty()) return;

    // 3. Ήδη επεξεργασμένα (τύπου 11x10.csv) vs Raw Logs
    if (isPreAveraged || entries.size() <= 40) {
        const double diam_m = extractPropDiameterMeters(
            targetProp.isEmpty() ? QFileInfo(filepath).baseName() : targetProp
        );
        for (const auto& e : entries) {
            PropellerData d;
            d.thrust = e.thrust;
            d.torque = e.torque;
            d.voltage = e.voltage;
            d.current = e.current;
            d.rpm = e.rpm;
            d.throttle = e.throttle;
            d.power = e.power;
            d.airspeed = e.airspeed;
            d.shaft_power = d.torque * (2.0 * M_PI * d.rpm / 60.0);

            double pForEff = (d.shaft_power > 0.1) ? d.shaft_power : d.power;
            d.efficiency = (pForEff > 0.1) ? (d.thrust * d.airspeed / pForEff) : 0.0;
            d.advance_ratio = (d.rpm > 0.0 && diam_m > 0.0)
                ? (d.airspeed / ((d.rpm / 60.0) * diam_m)) : 0.0;
            currentMeanData.append(d);
        }
    }
    else {
        bool hasAirspeed = std::any_of(entries.begin(), entries.end(),
            [](const LogEntry& e) { return e.airspeed > 1.0; });
        currentMeanData = calculateMeanValues(entries,
            hasAirspeed ? 1000.0 : 200.0,
            hasAirspeed ? 2.0 : 0.0,
            5);
    }
}

QVector<PropellerData> PropellerWindow::calculateMeanValues(
    const QVector<LogEntry>& rawEntries,
    double rpm_bin_step,
    double vel_bin_step,
    int min_samples)
{
    QVector<PropellerData> meanDataList;
    if (rawEntries.isEmpty()) return meanDataList;

    QMap<QPair<int, int>, QVector<LogEntry>> bins;
    for (const auto& e : rawEntries) {
        if (e.rpm < 500.0) continue;
        int rBin = static_cast<int>(std::round(e.rpm / rpm_bin_step));
        int vBin = (vel_bin_step > 0.0) ? static_cast<int>(std::round(e.airspeed / vel_bin_step)) : 0;
        bins[{vBin, rBin}].append(e);
    }

    const double prop_diameter_m = extractPropDiameterMeters(propellerBox->currentText());

    for (auto it = bins.cbegin(); it != bins.cend(); ++it) {
        const auto& group = it.value();
        if (group.size() < min_samples) continue;

        QVector<double> thrusts;
        thrusts.reserve(group.size());
        for (const auto& g : group) thrusts.append(g.thrust);
        std::sort(thrusts.begin(), thrusts.end());
        double medThrust = thrusts[thrusts.size() / 2];

        PropellerData meanData;
        int validCount = 0;

        for (const auto& g : group) {
            if (std::abs(medThrust) > 0.05 &&
                (g.thrust > 1.5 * medThrust || g.thrust < 0.5 * medThrust)) {
                continue;
            }
            meanData.thrust += g.thrust;
            meanData.torque += g.torque;
            meanData.rpm += g.rpm;
            meanData.current += g.current;
            meanData.voltage += g.voltage;
            meanData.throttle += g.throttle;
            meanData.power += g.power;
            meanData.airspeed += g.airspeed;
            ++validCount;
        }

        if (validCount < min_samples) continue;

        double n = static_cast<double>(validCount);
        meanData.thrust /= n;
        meanData.torque /= n;
        meanData.rpm /= n;
        meanData.current /= n;
        meanData.voltage /= n;
        meanData.throttle /= n;
        meanData.power /= n;
        meanData.airspeed /= n;

        double v = (meanData.airspeed > 0.01) ? meanData.airspeed : backend_handler->cfg.airspeed;
        meanData.shaft_power = meanData.torque * (2.0 * M_PI * meanData.rpm / 60.0);
        double pForEff = (meanData.shaft_power > 0.1) ? meanData.shaft_power : meanData.power;
        meanData.efficiency = (pForEff > 0.1) ? (meanData.thrust * v / pForEff) : 0.0;
        meanData.advance_ratio = (meanData.rpm > 0.0 && prop_diameter_m > 0.0)
            ? (v / ((meanData.rpm / 60.0) * prop_diameter_m)) : 0.0;

        meanDataList.append(meanData);
    }

    std::sort(meanDataList.begin(), meanDataList.end(),
        [](const PropellerData& a, const PropellerData& b) { return a.rpm < b.rpm; });

    return meanDataList;
}

void PropellerWindow::loadApcReference() {
    backend_handler->playAudio(backend_handler->audio_click_sfx_volume, "MainClick");
    QString filepath = QFileDialog::getOpenFileName(
        this, "Select APC Reference File", "",
        "APC Files (*.txt *.dat *.csv);;All Files (*.*)"
    );
    if (filepath.isEmpty()) return;

    apcByRpm = parseApcReferenceData(filepath);
    if (apcByRpm.isEmpty()) {
        qWarning() << "No valid APC data found in:" << filepath;
        return;
    }
    loadedApcName = QFileInfo(filepath).baseName();
    updateModeOptions();
    updateHeaders();
}

QMap<int, QVector<PropellerData>> PropellerWindow::parseApcReferenceData(const QString& filepath) {
    if (filepath.endsWith(".csv", Qt::CaseInsensitive)) {
        return parseApcCsv(filepath);
    }

    QMap<int, QVector<PropellerData>> apcMap;
    QFile file(filepath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        qWarning() << "Could not open APC file:" << filepath;
        return apcMap;
    }

    QTextStream in(&file);
    static const QRegularExpression rpmRe(R"(PROP\s+RPM\s*=\s*(\d+))");
    static const QRegularExpression wsRe(R"(\s+)");

    while (!in.atEnd()) {
        QString line = in.readLine();
        QRegularExpressionMatch m = rpmRe.match(line);
        if (!m.hasMatch()) continue;

        int rpmVal = m.captured(1).toInt();
        for (int i = 0; i < 3 && !in.atEnd(); ++i) in.readLine();

        QVector<PropellerData> block;
        while (!in.atEnd()) {
            QString dataLine = in.readLine().trimmed();
            if (dataLine.isEmpty()) break;

            QStringList parts = dataLine.split(wsRe, Qt::SkipEmptyParts);
            if (parts.size() >= 11) {
                PropellerData d;
                d.rpm = rpmVal;
                d.airspeed = parts[0].toDouble() * 0.44704; // mph -> m/s
                d.advance_ratio = parts[1].toDouble();
                d.power = parts[8].toDouble();           // W (Shaft)
                d.shaft_power = d.power;
                d.torque = parts[9].toDouble();           // N*m
                d.thrust = parts[10].toDouble();          // N
                d.efficiency = (d.power > 0.1) ? (d.airspeed * d.thrust / d.power) : 0.0;
                block.append(d);
            }
        }
        if (!block.isEmpty()) apcMap.insert(rpmVal, block);
    }
    return apcMap;
}

QMap<int, QVector<PropellerData>> PropellerWindow::parseApcCsv(const QString& filepath) {
    QMap<int, QVector<PropellerData>> apcMap;
    QFile file(filepath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        qWarning() << "Could not open APC CSV:" << filepath;
        return apcMap;
    }

    QTextStream in(&file);
    if (in.atEnd()) return apcMap;

    QString headerLine = in.readLine().trimmed();
    headerLine.remove(QChar(0xFEFF));
    QChar delim = headerLine.contains(';') ? ';' : ',';
    QStringList headers = headerLine.split(delim);

    int idxRpm = -1, idxV = -1, idxJ = -1, idxT = -1, idxP = -1, idxQ = -1, idxEff = -1;
    bool vIsMph = false;

    for (int i = 0; i < headers.size(); ++i) {
        QString h = headers[i].trimmed().toLower();
        if (h.contains("rpm")) idxRpm = i;
        else if (h.contains("airspeed") || h.contains("vel") || h == "v" || h.startsWith("v(") || h.startsWith("v ")) {
            idxV = i;
            if (h.contains("mph")) vIsMph = true;
        }
        else if (h == "j" || h.contains("advance")) idxJ = i;
        else if (h.contains("thrust")) idxT = i;
        else if (h.contains("power") || h == "pwr") idxP = i;
        else if (h.contains("torque")) idxQ = i;
        else if (h.contains("eff") || h == "pe") idxEff = i;
    }

    while (!in.atEnd()) {
        QString line = in.readLine().trimmed();
        if (line.isEmpty()) continue;

        QStringList parts = line.split(delim);
        auto getVal = [&](int idx) -> double {
            if (idx < 0 || idx >= parts.size()) return 0.0;
            QString s = parts[idx].trimmed();
            if (delim == ';') s.replace(',', '.');
            return s.toDouble();
            };

        double rpm = getVal(idxRpm);
        if (rpm <= 0.0) continue;

        PropellerData d;
        d.rpm = rpm;
        d.airspeed = getVal(idxV) * (vIsMph ? 0.44704 : 1.0);
        d.advance_ratio = getVal(idxJ);
        d.thrust = getVal(idxT);
        d.power = getVal(idxP);
        d.shaft_power = d.power;
        d.torque = getVal(idxQ);
        d.efficiency = (idxEff >= 0) ? getVal(idxEff)
            : ((d.power > 0.1) ? (d.airspeed * d.thrust / d.power) : 0.0);

        int rpmKey = static_cast<int>(std::round(rpm / 1000.0)) * 1000;
        apcMap[rpmKey].append(d);
    }
    return apcMap;
}

void PropellerWindow::refreshPlots() {

    auto extract = [](const PropellerData& data, const QString& param) -> double {
        const QHash<QString, double> values = {
            { "RPM", data.rpm },
            { "Airspeed (m/s)", data.airspeed },
            { "Advance Ratio (J)", data.advance_ratio },
            { "Thrust (N)", data.thrust },
            { "Power (W)", data.power },
            { "Efficiency", data.efficiency },
            { "Torque (N*m)", data.torque },
            { "Voltage (V)", data.voltage },
            { "Current (A)", data.current },
            { "Power (Shaft) (W)", data.shaft_power },
            { "Throttle(%)", data.throttle }
        };

        return values.value(param, 0.0);
        };

    const QString modeKey = modeBox ? modeBox->currentData().toString() : "STATIC";
    auto matchesMode = [&](const PropellerData& d) -> bool {
        if (modeKey == "ALL")    return true;
        if (modeKey == "STATIC") return d.airspeed <= 1.0;
        if (modeKey.startsWith("RPM:")) {
            int targetRpm = modeKey.mid(4).toInt();
            return std::abs(d.rpm - targetRpm) <= 300.0;
        }
        if (modeKey.startsWith("VEL:")) {
            int targetVel = modeKey.mid(4).toInt();
            return std::abs(d.airspeed - targetVel) <= 2.0;
        }
        return true;
        };

    auto buildSortedXY = [&](const QVector<PropellerData>& src,
        const QString& xParam, const QString& yParam,
        QVector<double>& outX, QVector<double>& outY) {
            QVector<QPair<double, double>> pts;
            pts.reserve(src.size());
            for (const auto& d : src) {
                pts.append({ extract(d, xParam), extract(d, yParam) });
            }
            std::sort(pts.begin(), pts.end(),
                [](const auto& a, const auto& b) { return a.first < b.first; });

            outX.reserve(pts.size());
            outY.reserve(pts.size());
            for (const auto& p : pts) {
                outX.append(p.first);
                outY.append(p.second);
            }
        };

    // --- BRANCH A: Σύγκριση όλων των προπελών μαζί ---
    if (compareAllBox && compareAllBox->isChecked()) {
        static const QVector<QColor> palette = {
            QColor("#38bdf8"), QColor("#facc15"), QColor("#4ade80"),
            QColor("#f87171"), QColor("#c084fc"), QColor("#fb923c"),
            QColor("#2dd4bf"), QColor("#f472b6"), QColor("#a3e635")
        };

        for (auto group : groups) {
            QCustomPlot* plot = group->graph->getPlot();
            while (plot->graphCount() > 1) plot->removeGraph(plot->graphCount() - 1);

            const QString curX = group->x_sel->currentText();
            const QString curY = group->y_sel->currentText();
            int colorIdx = 0;

            for (auto it = allPropsData.cbegin(); it != allPropsData.cend(); ++it) {
                QVector<PropellerData> filtered;
                for (const auto& d : it.value()) {
                    if (matchesMode(d)) filtered.append(d);
                }
                if (filtered.isEmpty()) continue;

                QVector<double> xs, ys;
                buildSortedXY(filtered, curX, curY, xs, ys);

                QCPGraph* g = (colorIdx == 0 && plot->graphCount() > 0) ? plot->graph(0) : plot->addGraph();
                g->setName(it.key());
                g->setData(xs, ys);

                QColor col = palette[colorIdx % palette.size()];
                g->setPen(QPen(col, 2));
                g->setScatterStyle(QCPScatterStyle(QCPScatterStyle::ssCircle, col, col, 6));
                ++colorIdx;
            }

            if (colorIdx == 0) {
                group->graph->setFullData({}, {});
            }
            else {
                plot->legend->setVisible(true);
                plot->rescaleAxes();
                plot->replot();
            }
        }
        return;
    }

    QVector<PropellerData> activeLog;
    double maxLogRpm = 0.0;
    for (const auto& d : currentMeanData) {
        if (matchesMode(d)) activeLog.append(d);
        if (d.rpm > maxLogRpm) maxLogRpm = d.rpm;
    }

    QVector<PropellerData> activeApc;
    if (modeKey == "STATIC") {
        for (auto it = apcByRpm.cbegin(); it != apcByRpm.cend(); ++it) {
            if (!it.value().isEmpty()) {
                if (maxLogRpm > 0.0 && it.key() > maxLogRpm + 1000.0) continue;
                activeApc.append(it.value().first());
            }
        }
    }
    else if (modeKey.startsWith("RPM:")) {
        int targetRpm = modeKey.mid(4).toInt();
        if (apcByRpm.contains(targetRpm)) activeApc = apcByRpm.value(targetRpm);
    }
    else if (modeKey == "ALL") {
        for (auto it = apcByRpm.cbegin(); it != apcByRpm.cend(); ++it) {
            if (maxLogRpm > 0.0 && it.key() > maxLogRpm + 1000.0) continue;
            activeApc.append(it.value());
        }
    }
    else if (modeKey.startsWith("VEL:")) {
        for (auto it = apcByRpm.cbegin(); it != apcByRpm.cend(); ++it) {
            for (const auto& d : it.value()) {
                if (matchesMode(d)) activeApc.append(d);
            }
        }
    }

    QString apcLabel = QString("%1 (%2)").arg(loadedApcName, modeBox ? modeBox->currentText() : "Static");

    for (auto group : groups) {
        QCustomPlot* plot = group->graph->getPlot();
        while (plot->graphCount() > 2) plot->removeGraph(plot->graphCount() - 1);

        QVector<double> x_vals, y_vals, apc_x, apc_y;
        const QString curX = group->x_sel->currentText();
        const QString curY = group->y_sel->currentText();

        buildSortedXY(activeLog, curX, curY, x_vals, y_vals);
        buildSortedXY(activeApc, curX, curY, apc_x, apc_y);

        // 1. Καθαρίζει αυτόματα και το valueLabel (0.00) όταν x_vals είναι άδειο
        group->graph->setFullData(x_vals, y_vals);
        if (plot->graphCount() > 0) {
            plot->graph(0)->setName(x_vals.isEmpty() ? "" : propellerBox->currentText());
        }

        // 2. Προσθήκη APC
        group->graph->addSecondaryData(apc_x, apc_y, apcLabel);

        // 3. Στο "All Data (Συνολικά)" δείχνουμε κουκκίδες (scatter) χωρίς γραμμή
        if (plot->graphCount() > 1) {
            QCPGraph* apcGraph = plot->graph(1);
            if (modeKey == "ALL") {
                apcGraph->setLineStyle(QCPGraph::lsNone);
                apcGraph->setScatterStyle(QCPScatterStyle(QCPScatterStyle::ssDisc, QColor("#facc15"), 4));
            }
            else {
                apcGraph->setLineStyle(QCPGraph::lsLine);
                apcGraph->setScatterStyle(QCPScatterStyle::ssNone);
            }
        }

        plot->rescaleAxes(true);
        plot->replot();
    }
}

void PropellerWindow::exportGraphs() {
    backend_handler->playAudio(backend_handler->audio_click_sfx_volume, "MainClick");
    QDir dir("Exports");
    if (!dir.exists()) dir.mkpath(".");

    QString propTag = (compareAllBox && compareAllBox->isChecked())
        ? "AllPropellers"
        : propellerBox->currentText().remove(QRegularExpression("[^A-Za-z0-9._-]"));
    QString modeTag = modeBox->currentText().remove(QRegularExpression("[^A-Za-z0-9]"));

    for (auto group : groups) {
        QString fileName = QString("Exports/%1_%2_%3_vs_%4.png")
            .arg(propTag, modeTag,
                QString(group->y_sel->currentText()).remove(QRegularExpression("[^A-Za-z0-9]")),
                QString(group->x_sel->currentText()).remove(QRegularExpression("[^A-Za-z0-9]")));
        if (group->graph->getPlot()->savePng(fileName, 1200, 800)) {
            qDebug() << "Saved graph to:" << fileName;
        }
    }
}

double PropellerWindow::extractPropDiameterMeters(const QString& propName) const {
    static const QRegularExpression re(R"((\d+(?:\.\d+)?)x\d+(?:\.\d+)?)",
        QRegularExpression::CaseInsensitiveOption);
    QRegularExpressionMatch match = re.match(propName);
    if (match.hasMatch()) {
        return match.captured(1).toDouble() * 0.0254;
    }
    return 0.254; // fallback 10"
}

void PropellerWindow::updateModeOptions() {
    if (!modeBox) return;

    QString prevSelection = modeBox->currentText();
    modeBox->blockSignals(true);
    modeBox->clear();

    modeBox->addItem("All Data (Συνολικά)", "ALL");
    modeBox->addItem("Static (0 m/s)", "STATIC");

    QSet<int> rpms;
    QSet<int> vels;
    bool hasStaticPoints = false;

    auto collectFromVec = [&](const QVector<PropellerData>& vec) {
        for (const auto& d : vec) {
            if (d.airspeed <= 1.0) hasStaticPoints = true;
            int r = static_cast<int>(std::round(d.rpm / 1000.0)) * 1000;
            if (r >= 1000) rpms.insert(r);
            int v = static_cast<int>(std::round(d.airspeed / 6.0)) * 6;
            if (v >= 6) vels.insert(v);
        }
        };

    if (compareAllBox && compareAllBox->isChecked()) {
        for (const auto& vec : allPropsData) collectFromVec(vec);
    }
    else {
        collectFromVec(currentMeanData);
        for (auto it = apcByRpm.cbegin(); it != apcByRpm.cend(); ++it) rpms.insert(it.key());
    }

    QList<int> sortedRpms = rpms.values();
    std::sort(sortedRpms.begin(), sortedRpms.end());
    for (int r : sortedRpms) {
        modeBox->addItem(QString("%1 RPM").arg(r), QString("RPM:%1").arg(r));
    }

    QList<int> sortedVels = vels.values();
    std::sort(sortedVels.begin(), sortedVels.end());
    for (int v : sortedVels) {
        modeBox->addItem(QString("%1 m/s").arg(v), QString("VEL:%1").arg(v));
    }

    int idx = modeBox->findText(prevSelection);
    // Αν το log έχει μόνο δεδομένα σήραγγας (όπως το 11x10.csv), γυρνάει αυτόματα στο πρώτο RPM
    if (!hasStaticPoints && (!currentMeanData.isEmpty() || !allPropsData.isEmpty()) &&
        (idx == -1 || modeBox->itemData(idx).toString() == "STATIC") && modeBox->count() > 2) {
        modeBox->setCurrentIndex(2);
        for (auto g : groups) {
            g->x_sel->blockSignals(true);
            g->x_sel->setCurrentText("Airspeed (m/s)");
            g->x_sel->blockSignals(false);
        }
    }
    else {
        modeBox->setCurrentIndex(idx != -1 ? idx : 1);
    }

    modeBox->blockSignals(false);
}

void PropellerWindow::autoLoadApcForPropeller(const QString& propName) {
    apcByRpm.clear();
    loadedApcName = "APC";
    if (propName.trimmed().isEmpty()) return;

    QStringList candidatePaths = {
        QCoreApplication::applicationDirPath() + "/APC_Data",
        QDir::currentPath() + "/APC_Data"
    };

    QDir apcDir;
    for (const QString& p : candidatePaths) {
        if (QDir(p).exists()) {
            apcDir.setPath(p);
            break;
        }
    }
    if (!apcDir.exists()) {
        qWarning() << "APC_Data folder not found.";
        return;
    }

    QStringList files = apcDir.entryList({ "*.csv", "*.txt", "*.dat" }, QDir::Files);
    if (files.isEmpty()) return;

    static const QRegularExpression sizeRe(R"(\d+(?:\.\d+)?x\d+(?:\.\d+)?)",
        QRegularExpression::CaseInsensitiveOption);
    QString propClean = propName.trimmed();
    QRegularExpressionMatch m = sizeRe.match(propClean);
    QString propSize = m.hasMatch() ? m.captured(0) : "";

    QString matchedFile;
    for (const QString& f : files) {
        if (f.contains(propClean, Qt::CaseInsensitive)) {
            matchedFile = apcDir.filePath(f);
            break;
        }
    }
    if (matchedFile.isEmpty() && !propSize.isEmpty()) {
        for (const QString& f : files) {
            QRegularExpressionMatch fm = sizeRe.match(f);
            if (fm.hasMatch() && fm.captured(0).compare(propSize, Qt::CaseInsensitive) == 0) {
                matchedFile = apcDir.filePath(f);
                break;
            }
        }
    }

    if (matchedFile.isEmpty()) {
        qDebug() << "No matching APC file found for:" << propName;
        return;
    }

    loadedApcName = QFileInfo(matchedFile).baseName();
    qDebug() << "Auto-loaded APC file:" << matchedFile;
    apcByRpm = parseApcReferenceData(matchedFile);
}

void PropellerWindow::loadAllLogsFromFolder() {
    allPropsData.clear();

    QStringList candidateDirs = {
        backend_handler->log_directory,
        QCoreApplication::applicationDirPath() + "/Logs",
        QDir::currentPath() + "/Logs"
    };

    QSet<QString> visitedDirs;
    QVector<PropellerData> backupCurrent = currentMeanData;

    for (const QString& d : candidateDirs) {
        QDir logsDir(d);
        if (!logsDir.exists()) continue;

        QString canonical = logsDir.canonicalPath();
        if (visitedDirs.contains(canonical)) continue;
        visitedDirs.insert(canonical);

        for (const QString& file : logsDir.entryList({ "*.csv" }, QDir::Files)) {
            QString propName = QFileInfo(file).baseName();
            if (allPropsData.contains(propName)) continue;

            loadLogFromFile(logsDir.filePath(file), "");
            if (!currentMeanData.isEmpty()) {
                allPropsData.insert(propName, currentMeanData);
                qDebug() << "Loaded log for PDF:" << logsDir.filePath(file)
                    << "| points:" << currentMeanData.size();
            }
        }
    }
    currentMeanData = backupCurrent;
}

void PropellerWindow::exportAllGraphs() {
    backend_handler->playAudio(backend_handler->audio_click_sfx_volume, "MainClick");

    loadAllLogsFromFolder();
    if (allPropsData.isEmpty()) {
        QMessageBox::warning(this, "Export PDF", "Δεν βρέθηκαν αρχεία .csv στον φάκελο Logs/.");
        return;
    }

    QDir().mkpath("Exports");

    auto extract = [](const PropellerData& d, const QString& p) -> double {
        if (p == "Airspeed (m/s)")    return d.airspeed;
        if (p == "Thrust (N)")        return d.thrust;
        if (p == "Current (A)")       return d.current;
        if (p == "Power (Shaft) (W)") return d.shaft_power;
        if (p == "Torque (N*m)")      return d.torque;
        if (p == "Advance Ratio (J)") return d.advance_ratio;
        if (p == "Efficiency")        return d.efficiency;
        return 0.0;
        };

    struct Series {
        QString name;
        QVector<double> x, y;
        bool dashed = false;
        bool scatterOnly = false;
    };

    static const QVector<QColor> palette = {
        QColor("#1f77b4"), QColor("#d62728"), QColor("#2ca02c"),
        QColor("#ff7f0e"), QColor("#9467bd"), QColor("#17becf"),
        QColor("#e377c2"), QColor("#8c564b"), QColor("#bcbd22")
    };

    QMap<QString, QColor> propColors;
    int cIdx = 0;
    for (auto it = allPropsData.cbegin(); it != allPropsData.cend(); ++it) {
        if (cIdx < palette.size()) {
            propColors[it.key()] = palette[cIdx];
        }
        else {
            propColors[it.key()] = QColor::fromHsv((cIdx * 47) % 360, 200, 210);
        }
        ++cIdx;
    }

    // Helper: σχεδιάζει ένα γράφημα και το προσθέτει ως νέα σελίδα στο ενεργό PDF
    auto addChartPage = [&](QPdfWriter& pdf, QPainter& painter, bool& firstPage,
        const QString& title, const QString& xLabel, const QString& yLabel,
        const QVector<Series>& seriesList) {

            if (seriesList.isEmpty()) return;

            QCustomPlot plot;
            plot.setBackground(Qt::white);
            plot.xAxis->setLabel(xLabel);
            plot.yAxis->setLabel(yLabel);
            plot.xAxis->setLabelFont(QFont("Segoe UI", 12, QFont::DemiBold));
            plot.yAxis->setLabelFont(QFont("Segoe UI", 12, QFont::DemiBold));

            plot.plotLayout()->insertRow(0);
            plot.plotLayout()->addElement(0, 0, new QCPTextElement(&plot, title, QFont("Segoe UI", 15, QFont::Bold)));

            for (int i = 0; i < seriesList.size(); ++i) {
                const auto& s = seriesList[i];
                if (s.x.isEmpty()) continue;

                QVector<QPair<double, double>> pts;
                pts.reserve(s.x.size());
                for (int k = 0; k < s.x.size(); ++k) pts.append({ s.x[k], s.y[k] });
                std::sort(pts.begin(), pts.end(), [](const auto& a, const auto& b) { return a.first < b.first; });

                QVector<double> sx, sy;
                sx.reserve(pts.size());
                sy.reserve(pts.size());
                for (const auto& pt : pts) { sx.append(pt.first); sy.append(pt.second); }

                QCPGraph* g = plot.addGraph();
                g->setName(s.name);
                g->setData(sx, sy);

                QColor col = propColors.contains(s.name) ? propColors.value(s.name) : palette[i % palette.size()];
                if (s.scatterOnly) {
                    g->setLineStyle(QCPGraph::lsNone);
                    g->setScatterStyle(QCPScatterStyle(QCPScatterStyle::ssDisc, col, 7));
                }
                else {
                    QPen pen(col, 2.4);
                    if (s.dashed) pen.setStyle(Qt::DashLine);
                    g->setPen(pen);
                    if (!s.dashed) {
                        g->setScatterStyle(QCPScatterStyle(QCPScatterStyle::ssCircle, col, Qt::white, 6));
                    }
                }
            }

            if (plot.graphCount() == 0) return;

            plot.legend->setVisible(true);
            plot.legend->setBrush(QBrush(QColor(255, 255, 255, 225)));
            plot.rescaleAxes(true);
            plot.xAxis->scaleRange(1.08, plot.xAxis->range().center());
            plot.yAxis->scaleRange(1.08, plot.yAxis->range().center());

            if (!firstPage) pdf.newPage();
            firstPage = false;

            // Υψηλή ανάλυση (1600x1050) προσαρμοσμένη καθαρά στη σελίδα A4 Landscape
            QPixmap pix = plot.toPixmap(1600, 1050);
            QRect pageRect = painter.viewport();
            QSize scaled = pix.size().scaled(pageRect.size(), Qt::KeepAspectRatio);
            QRect target((pageRect.width() - scaled.width()) / 2,
                (pageRect.height() - scaled.height()) / 2,
                scaled.width(), scaled.height());
            painter.drawPixmap(target, pix);
        };

    auto configurePdf = [](QPdfWriter& pdf) {
        pdf.setPageSize(QPageSize(QPageSize::A4));
        pdf.setPageOrientation(QPageLayout::Landscape);
        pdf.setPageMargins(QMarginsF(10, 10, 10, 10), QPageLayout::Millimeter);
        pdf.setResolution(150);
        };

    // Συλλογή όλων των RPM και Airspeeds
    QSet<int> allRpms, allVels;
    for (const auto& vec : allPropsData) {
        for (const auto& d : vec) {
            int r = static_cast<int>(std::round(d.rpm / 1000.0)) * 1000;
            if (r >= 1000) allRpms.insert(r);
            int v = static_cast<int>(std::round(d.airspeed / 6.0)) * 6;
            if (v >= 6) allVels.insert(v);
        }
    }
    QList<int> sortedRpms = allRpms.values(); std::sort(sortedRpms.begin(), sortedRpms.end());
    QList<int> sortedVels = allVels.values(); std::sort(sortedVels.begin(), sortedVels.end());

    QStringList createdPdfs;

    // =========================================================================
    // PDF 1: ΣΥΓΚΡΙΣΗ ΟΛΩΝ ΤΩΝ ΠΡΟΠΕΛΩΝ
    // =========================================================================
    {
        QString pdfPath = QDir("Exports").absoluteFilePath("All_Propellers_Comparison.pdf");
        QPdfWriter pdf(pdfPath);
        configurePdf(pdf);
        QPainter painter(&pdf);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        bool firstPage = true;

        // 1) Airspeed vs Thrust / Current / Power (Shaft) at every RPM
        const QList<QString> rpmYParams = { "Thrust (N)", "Current (A)", "Power (Shaft) (W)" };
        for (const QString& yParam : rpmYParams) {
            for (int rpm : sortedRpms) {
                QVector<Series> list;
                for (auto it = allPropsData.cbegin(); it != allPropsData.cend(); ++it) {
                    Series s;
                    s.name = it.key();
                    for (const auto& d : it.value()) {
                        if (std::abs(d.rpm - rpm) <= 300.0) {
                            s.x.append(extract(d, "Airspeed (m/s)"));
                            s.y.append(extract(d, yParam));
                        }
                    }
                    if (!s.x.isEmpty()) list.append(s);
                }
                addChartPage(pdf, painter, firstPage,
                    QString("All Propellers: %1 vs Airspeed @ %2 RPM").arg(yParam).arg(rpm),
                    "Airspeed (m/s)", yParam, list);
            }
        }

        // 2) Current vs Thrust at every Airspeed
        for (int vel : sortedVels) {
            QVector<Series> list;
            for (auto it = allPropsData.cbegin(); it != allPropsData.cend(); ++it) {
                Series s;
                s.name = it.key();
                for (const auto& d : it.value()) {
                    if (std::abs(d.airspeed - vel) <= 2.0) {
                        s.x.append(extract(d, "Current (A)"));
                        s.y.append(extract(d, "Thrust (N)"));
                    }
                }
                if (!s.x.isEmpty()) list.append(s);
            }
            addChartPage(pdf, painter, firstPage,
                QString("All Propellers: Thrust vs Current @ %1 m/s").arg(vel),
                "Current (A)", "Thrust (N)", list);
        }

        // 3) J - η (Συνολικά)
        {
            QVector<Series> list;
            for (auto it = allPropsData.cbegin(); it != allPropsData.cend(); ++it) {
                Series s;
                s.name = it.key();
                s.scatterOnly = true;
                for (const auto& d : it.value()) {
                    if (d.efficiency > 0.0 && d.efficiency <= 1.0 && d.advance_ratio > 0.0) {
                        s.x.append(d.advance_ratio);
                        s.y.append(d.efficiency);
                    }
                }
                if (!s.x.isEmpty()) list.append(s);
            }
            addChartPage(pdf, painter, firstPage,
                "All Propellers: Efficiency (η) vs Advance Ratio (J) - Total",
                "Advance Ratio (J)", "Efficiency (η)", list);
        }

        painter.end();
        if (!firstPage) createdPdfs.append(pdfPath);
    }

    // =========================================================================
    // PDF 2+: ΣΥΓΚΡΙΣΗ ΜΕ APC (1 πολυσέλιδο PDF ανά προπέλα)
    // =========================================================================
    auto backupApc = apcByRpm;
    QString backupApcName = loadedApcName;

    const QList<std::tuple<QString, QString>> apcPairs = {
        { "Airspeed (m/s)",    "Thrust (N)" },
        { "Airspeed (m/s)",    "Torque (N*m)" },
        { "Airspeed (m/s)",    "Power (Shaft) (W)" },
        { "Advance Ratio (J)", "Efficiency" }
    };

    for (auto it = allPropsData.cbegin(); it != allPropsData.cend(); ++it) {
        const QString propName = it.key();
        const auto& propData = it.value();

        autoLoadApcForPropeller(propName);
        if (apcByRpm.isEmpty()) continue;

        QString safeProp = propName;
        safeProp.replace(QRegularExpression("[^A-Za-z0-9._-]"), "_");
        QString pdfPath = QDir("Exports").absoluteFilePath(QString("APC_Comparison_%1.pdf").arg(safeProp));

        QPdfWriter pdf(pdfPath);
        configurePdf(pdf);
        QPainter painter(&pdf);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        bool firstPage = true;

        QSet<int> propRpms;
        for (const auto& d : propData) {
            int r = static_cast<int>(std::round(d.rpm / 1000.0)) * 1000;
            if (r >= 1000) propRpms.insert(r);
        }
        QList<int> sortedPropRpms = propRpms.values();
        std::sort(sortedPropRpms.begin(), sortedPropRpms.end());

        for (const auto& pair : apcPairs) {
            QString xParam = std::get<0>(pair);
            QString yParam = std::get<1>(pair);

            for (int rpm : sortedPropRpms) {
                if (!apcByRpm.contains(rpm)) continue;

                Series expSeries;
                expSeries.name = propName + " (Measured)";
                for (const auto& d : propData) {
                    if (std::abs(d.rpm - rpm) <= 300.0) {
                        expSeries.x.append(extract(d, xParam));
                        expSeries.y.append(extract(d, yParam));
                    }
                }
                if (expSeries.x.isEmpty()) continue;

                Series apcSeries;
                apcSeries.name = loadedApcName + " (APC)";
                apcSeries.dashed = true;
                for (const auto& d : apcByRpm.value(rpm)) {
                    apcSeries.x.append(extract(d, xParam));
                    apcSeries.y.append(extract(d, yParam));
                }

                addChartPage(pdf, painter, firstPage,
                    QString("%1 vs %2: %3 vs %4 @ %5 RPM")
                    .arg(propName, loadedApcName, yParam, xParam).arg(rpm),
                    xParam, yParam, { expSeries, apcSeries });
            }
        }

        painter.end();
        if (!firstPage) createdPdfs.append(pdfPath);
        else QFile::remove(pdfPath);
    }

    apcByRpm = backupApc;
    loadedApcName = backupApcName;

    // Ανοίγει αυτόματα το 1ο PDF (και τον φάκελο Exports) για να τα δει αμέσως
    if (!createdPdfs.isEmpty()) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(createdPdfs.first()));
        QDesktopServices::openUrl(QUrl::fromLocalFile(QDir("Exports").absolutePath()));
    }

    QMessageBox::information(this, "PDF Export Complete",
        QString("Δημιουργήθηκαν %1 πολυσέλιδα PDF στον φάκελο Exports/.").arg(createdPdfs.size()));
}