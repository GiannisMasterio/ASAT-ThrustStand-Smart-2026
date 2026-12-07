#include "PropellerWindow.h"
#include "Constants.h"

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

    // Μικρά labels με κεφαλαία και απόσταση γραμμάτων
    auto makeSectionLabel = [this](const QString& text) {
        QLabel* l = new QLabel(text, this);
        l->setObjectName("SectionLabel");
        QFont f("Segoe UI", 10, QFont::DemiBold);
        f.setLetterSpacing(QFont::AbsoluteSpacing, 2);
        l->setFont(f);
        return l;
        };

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
    modeBox->setFixedWidth(200);
    modeBox->setMinimumHeight(40);
    modeBox->addItem("Static (0 m/s)"); // default πριν φορτωθούν δεδομένα

    top_row->addStretch();
    top_row->addWidget(prop_label);
    top_row->addSpacing(14);
    top_row->addWidget(propellerBox);
    top_row->addSpacing(32);
    top_row->addWidget(mode_label);
    top_row->addSpacing(14);
    top_row->addWidget(modeBox);
    top_row->addStretch();
    main_layout->addLayout(top_row);

    // --- Γραφήματα ---
    QHBoxLayout* graphs_layout = new QHBoxLayout();
    graphs_layout->setSpacing(24);
    QStringList log_params = { "RPM", "Throttle(%)" , "Advance Ratio (J)", "Thrust (N)", "Power (W)", "Efficiency", "Torque (N*m)", "Voltage (V)", "Current (A)","Airspeed (m/s)" };

    auto createGraphColumn = [&](QString defaultX, QString defaultY) {
        QVBoxLayout* col = new QVBoxLayout();
        col->setSpacing(12);

        GraphGroup* g = new GraphGroup();
        g->x_sel = new QComboBox();
        g->y_sel = new QComboBox();
        g->x_sel->addItems(log_params);
        g->y_sel->addItems(log_params);
        g->x_sel->setMinimumWidth(170);
        g->y_sel->setMinimumWidth(170);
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
    graphs_layout->addLayout(createGraphColumn("RPM", "Power (W)"), 1);
    main_layout->addLayout(graphs_layout, 1);
    updateHeaders();

    // --- Footer ---
    QHBoxLayout* footer = new QHBoxLayout();
    footer->setSpacing(16);
    QPushButton* btn_export = new QPushButton("Export Graphs", this);
    QPushButton* btn_apc = new QPushButton("Load APC Reference", this);
    QPushButton* btn_load = new QPushButton("Load Log Data", this);

    for (auto btn : { btn_export, btn_apc, btn_load }) {
        btn->setFixedSize(210, 46);
        btn->setCursor(Qt::PointingHandCursor);
    }
    btn_load->setObjectName("PrimaryButton");   // το κύριο κουμπί, γεμάτο μπλε

    footer->addStretch();
    footer->addWidget(btn_export);
    footer->addWidget(btn_apc);
    footer->addWidget(btn_load);
    footer->addStretch();
    main_layout->addLayout(footer);

    connect(btn_load, &QPushButton::clicked, this, &PropellerWindow::loadLogData);
    connect(btn_apc, &QPushButton::clicked, this, &PropellerWindow::loadApcReference);
    connect(btn_export, &QPushButton::clicked, this, &PropellerWindow::exportGraphs);
    connect(modeBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() {
        bool isStatic = !modeBox->currentData().isValid();
        QString targetX = isStatic ? "RPM" : "Airspeed (m/s)";
        for (auto g : groups) {
            g->x_sel->blockSignals(true);
            g->x_sel->setCurrentText(targetX);
            g->x_sel->blockSignals(false);
        }
        updateHeaders(); // ενημερώνει τίτλους αξόνων και καλεί refreshPlots()
        });
    connect(propellerBox, &QComboBox::currentTextChanged, this, [this](const QString& prop) {
        autoLoadApcForPropeller(prop);
        updateModeOptions();
        refreshPlots();
        });

    autoLoadApcForPropeller(propellerBox->currentText());
    updateModeOptions();
    refreshPlots();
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
    QString targetProp = propellerBox->currentText();

    QString initialPath = QCoreApplication::applicationDirPath() + QDir::separator() + "Logs";
    QString filepath = QFileDialog::getOpenFileName(this, "Select Log Data CSV", initialPath, "CSV Files (*.csv);;Text Files (*.txt);;All Files (*.*)");

    if (filepath.isEmpty()) return;

    QFile file(filepath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        qWarning() << "Could not open log file:" << filepath;
        return;
    }

    QTextStream in(&file);
    QVector<LogEntry> filteredEntries;
    bool isFirstLine = true;

    while (!in.atEnd()) {
        QString line = in.readLine().trimmed();
        if (line.isEmpty()) continue;

        // Κόβουμε τη γραμμή με βάση το ερωτηματικό ή το κόμμα (ανάλογα τι χρησιμοποιεί το CSV σου)
        QStringList parts = line.split(QRegularExpression("[,;]"), Qt::SkipEmptyParts);

        // Χρησιμοποιούμε contains("Timestamp") για ασφάλεια, μήπως υπάρχει κάποιος κρυφός χαρακτήρας
        if (isFirstLine && parts.at(0).contains("Timestamp")) {
            isFirstLine = false;
            continue;
        }

        // Τώρα η Προπέλα είναι στο index 8 και συνολικά έχουμε 11 στήλες (0 έως 10)
        if (parts.size() >= 11 && parts.at(8).trimmed() == targetProp) {
            LogEntry entry;
            entry.thrust = parts.at(1).toDouble();
            entry.torque = parts.at(2).toDouble();
            entry.voltage = parts.at(3).toDouble();
            entry.current = parts.at(4).toDouble();
            entry.rpm = parts.at(5).toDouble();
            entry.throttle = parts.at(6).toDouble();
            entry.power = parts.at(7).toDouble();

            filteredEntries.append(entry);
        }
    }
    file.close();

    currentMeanData = calculateMeanValues(filteredEntries, 200.0, 0.0, 5);
    if (apcByRpm.isEmpty()) {
        autoLoadApcForPropeller(targetProp);
    }
    updateModeOptions();
    refreshPlots();
}

QVector<PropellerData> PropellerWindow::calculateMeanValues(
    const QVector<LogEntry>& rawEntries,
    double rpm_bin_step,      // π.χ. 200.0 για static, ή 1000.0 για σήραγγα
    double vel_bin_step,      // π.χ. 2.0 m/s (0.0 αν είναι static)
    int min_samples)          // π.χ. 5 δείγματα για να αγνοεί τα ramp-up transients
{
    QVector<PropellerData> meanDataList;
    if (rawEntries.isEmpty()) return meanDataList;

    // 1. Ομαδοποίηση σε (velBin, rpmBin) ανεξάρτητα από τη χρονική σειρά
    QMap<QPair<int, int>, QVector<LogEntry>> bins;
    for (const auto& e : rawEntries) {
        if (e.rpm < 500.0) continue; // αγνόησε idle/μηδενικά RPM
        int rBin = static_cast<int>(std::round(e.rpm / rpm_bin_step));
        int vBin = (vel_bin_step > 0.0) ? static_cast<int>(std::round(e.airspeed / vel_bin_step)) : 0;
        bins[{vBin, rBin}].append(e);
    }

    const double prop_diameter_m = extractPropDiameterMeters(propellerBox->currentText());

    // 2. Median outlier rejection + Μέσοι όροι ανά bin
    for (auto it = bins.cbegin(); it != bins.cend(); ++it) {
        const auto& group = it.value();
        if (group.size() < min_samples) continue;

        // Υπολογισμός διαμέσου (median) Thrust (όπως στο teliko.m)
        QVector<double> thrusts;
        thrusts.reserve(group.size());
        for (const auto& g : group) thrusts.append(g.thrust);
        std::sort(thrusts.begin(), thrusts.end());
        double medThrust = thrusts[thrusts.size() / 2];

        PropellerData meanData;
        int validCount = 0;

        for (const auto& g : group) {
            // Κρατάμε μόνο τιμές εντός [0.5*med, 1.5*med] (αν med > 0.05 N)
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
        meanData.efficiency = (meanData.power > 0.1) ? (meanData.thrust * v / meanData.power) : 0.0;
        meanData.advance_ratio = (meanData.rpm > 0.0 && prop_diameter_m > 0.0)
            ? (v / ((meanData.rpm / 60.0) * prop_diameter_m)) : 0.0;

        meanDataList.append(meanData);
    }

    // Ταξινόμηση κατά RPM (ή Airspeed) για καθαρές γραμμές στα plots
    std::sort(meanDataList.begin(), meanDataList.end(),
        [](const PropellerData& a, const PropellerData& b) { return a.rpm < b.rpm; });

    return meanDataList;
}

void PropellerWindow::loadApcReference() {
    backend_handler->playAudio(backend_handler->audio_click_sfx_volume, "MainClick");
    QString filepath = QFileDialog::getOpenFileName(this, "Select APC Reference Text", "", "Text Files (*.txt)");
    if (filepath.isEmpty()) return;

    apcByRpm = parseApcReferenceData(filepath);
    if (apcByRpm.isEmpty()) {
        qWarning() << "No valid APC data found in:" << filepath;
        return;
    }

    updateModeOptions();
    refreshPlots();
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

        // Skip τις 3 γραμμές headers (όπως στο comparison_static.m / comparison_new.m)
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
                d.power = parts[8].toDouble();           // W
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

    // 1. Αυτόματη ανίχνευση στηλών από τη γραμμή header
    QString headerLine = in.readLine().trimmed();
    QStringList headers = headerLine.split(QRegularExpression("[,;]"));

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

    // 2. Ανάγνωση δεδομένων και ομαδοποίηση ανά 1000 RPM
    while (!in.atEnd()) {
        QString line = in.readLine().trimmed();
        if (line.isEmpty()) continue;

        QStringList parts = line.split(QRegularExpression("[,;]"));
        auto getVal = [&](int idx) -> double {
            return (idx >= 0 && idx < parts.size()) ? parts[idx].trimmed().toDouble() : 0.0;
            };

        double rpm = getVal(idxRpm);
        if (rpm <= 0.0) continue;

        PropellerData d;
        d.rpm = rpm;
        d.airspeed = getVal(idxV) * (vIsMph ? 0.44704 : 1.0);
        d.advance_ratio = getVal(idxJ);
        d.thrust = getVal(idxT);
        d.power = getVal(idxP);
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
        if (param == "RPM") return data.rpm;
        if (param == "Airspeed (m/s)") return data.airspeed;
        if (param == "Advance Ratio (J)") return data.advance_ratio;
        if (param == "Thrust (N)") return data.thrust;
        if (param == "Power (W)") return data.power;
        if (param == "Efficiency") return data.efficiency;
        if (param == "Torque (N*m)") return data.torque;
        if (param == "Voltage (V)") return data.voltage;
        if (param == "Current (A)") return data.current;
        if (param == "Throttle(%)") return data.throttle;
        return 0.0;
        };

    const bool isStatic = (modeBox == nullptr || !modeBox->currentData().isValid());
    const int targetRpm = isStatic ? 0 : modeBox->currentData().toInt();

    // 1. Φιλτράρισμα των Log data ανάλογα με το mode
    QVector<PropellerData> activeLog;
    double maxLogRpm = 0.0;
    for (const auto& d : currentMeanData) {
        if (isStatic) {
            // Στο static κρατάμε σημεία με ~0 m/s (ή όλα αν δεν υπάρχει αισθητήρας airspeed)
            if (d.airspeed <= 1.0) activeLog.append(d);
        }
        else {
            // Στη σήραγγα κρατάμε ±150 RPM γύρω από το επιλεγμένο RPM (όπως comparison_new / Plotter_pro_max)
            if (std::abs(d.rpm - targetRpm) <= 150.0) activeLog.append(d);
        }
        if (d.rpm > maxLogRpm) maxLogRpm = d.rpm;
    }

    // 2. Επιλογή αντίστοιχων APC data από το QMap
    QVector<PropellerData> activeApc;
    if (isStatic) {
        // Παίρνουμε τη γραμμή V = 0 (first) από κάθε RPM block (όπως comparison_static.m)
        for (auto it = apcByRpm.cbegin(); it != apcByRpm.cend(); ++it) {
            if (!it.value().isEmpty()) {
                // Κόβουμε τα πολύ υψηλά RPM της APC (π.χ. 20k) για να μη χαλάει το scale του γραφήματος
                if (maxLogRpm > 0.0 && it.key() > maxLogRpm + 1000.0) continue;
                activeApc.append(it.value().first());
            }
        }
    }
    else if (apcByRpm.contains(targetRpm)) {
        activeApc = apcByRpm.value(targetRpm);
    }

    // Helper για εξαγωγή & ταξινόμηση ζευγών (x, y) κατά X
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

    // 3. Ενημέρωση όλων των γραφημάτων
    for (auto group : groups) {
        QVector<double> x_vals, y_vals, apc_x, apc_y;
        const QString curX = group->x_sel->currentText();
        const QString curY = group->y_sel->currentText();

        buildSortedXY(activeLog, curX, curY, x_vals, y_vals);
        buildSortedXY(activeApc, curX, curY, apc_x, apc_y);

        group->graph->setFullData(x_vals, y_vals);
        QString apcLabel = isStatic ? "APC Static (0 m/s)"
            : QString("APC @ %1 RPM").arg(targetRpm);
        group->graph->addSecondaryData(apc_x, apc_y, apcLabel);
    }
}

void PropellerWindow::exportGraphs() {
    backend_handler->playAudio(backend_handler->audio_click_sfx_volume, "MainClick");
    QDir dir("Exports");
    if (!dir.exists()) dir.mkpath(".");

    for (auto group : groups) {
        QString fileName = QString("Exports/Comparison_%1_vs_%2.png")
            .arg(QString(group->y_sel->currentText()).remove(QRegularExpression("[^A-Za-z0-9]")),
                QString(group->x_sel->currentText()).remove(QRegularExpression("[^A-Za-z0-9]")));
        if (group->graph->getPlot()->savePng(fileName, 1200, 800)) {
            qDebug() << "Saved graph to:" << fileName;
        }
    }
}

double PropellerWindow::extractPropDiameterMeters(const QString& propName) const{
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
    modeBox->addItem("Static (0 m/s)");

    QSet<int> rpms;
    for (auto it = apcByRpm.cbegin(); it != apcByRpm.cend(); ++it) {
        rpms.insert(it.key());
    }
    for (const auto& d : currentMeanData) {
        int rounded = static_cast<int>(std::round(d.rpm / 1000.0)) * 1000;
        if (rounded >= 1000) rpms.insert(rounded);
    }

    QList<int> sortedRpms = rpms.values();
    std::sort(sortedRpms.begin(), sortedRpms.end());
    for (int r : sortedRpms) {
        modeBox->addItem(QString("%1 RPM").arg(r), r);
    }

    int idx = modeBox->findText(prevSelection);
    modeBox->setCurrentIndex(idx != -1 ? idx : 0);
    modeBox->blockSignals(false);
}

void PropellerWindow::autoLoadApcForPropeller(const QString& propName) {
    apcByRpm.clear();
    if (propName.trimmed().isEmpty()) return;

    QStringList candidatePaths = {
        QCoreApplication::applicationDirPath() + "/APC_Data", // Compiled Project / x64/Debug
        QDir::currentPath() + "/APC_Data"                     // ThrustStand/APC_Data (VS Debug)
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

    // Εξαγωγή μεγέθους π.χ. "12x6" ή "13x6.5" από το όνομα της προπέλας
    static const QRegularExpression sizeRe(R"(\d+(?:\.\d+)?x\d+(?:\.\d+)?)",
        QRegularExpression::CaseInsensitiveOption);
    QString propClean = propName.trimmed();
    QRegularExpressionMatch m = sizeRe.match(propClean);
    QString propSize = m.hasMatch() ? m.captured(0) : "";

    QString matchedFile;

    // 1η προτεραιότητα: το όνομα του αρχείου περιέχει ακριβώς το propName (π.χ. "13x6.5E")
    for (const QString& f : files) {
        if (f.contains(propClean, Qt::CaseInsensitive)) {
            matchedFile = apcDir.filePath(f);
            break;
        }
    }

    // 2η προτεραιότητα: ταίριασμα μόνο με το μέγεθος (π.χ. "13x6.5")
    if (matchedFile.isEmpty() && !propSize.isEmpty()) {
        for (const QString& f : files) {
            if (f.contains(propSize, Qt::CaseInsensitive)) {
                matchedFile = apcDir.filePath(f);
                break;
            }
        }
    }

    if (matchedFile.isEmpty()) {
        qDebug() << "No matching APC file found for:" << propName;
        return;
    }

    qDebug() << "Auto-loaded APC file:" << matchedFile;
    apcByRpm = parseApcReferenceData(matchedFile);
}

