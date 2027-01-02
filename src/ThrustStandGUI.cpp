#include "thruststandgui.h"
#include "containers.h"
#include "backendhandler.h"
#include "constants.h"
#include <functional>

ThrustStandGUI::ThrustStandGUI(QWidget* parent) : QMainWindow(parent)
{
    backend_handler = new BackendHandler(this, nullptr);
    setupSettingsFields();
    setupExperimentFields();
    loadSettings();

    if (backend_handler->registered_controllers.contains(selected_controller_name))
        backend_handler->setSelectedController(selected_controller_name);

    setWindowTitle(WINDOW_NAME);
    resize(RES_WIDTH, RES_HEIGHT);
    setWindowIcon(QIcon(ICONPATH));

    graphic_timer = new QTimer(this);

    createMainScene();

    // sender - signal - receiver - pointer se function poy kalei o receiver 
    connect(backend_handler, &BackendHandler::telemetryUpdated, this, &ThrustStandGUI::updateBottomToolbar);
    connect(backend_handler, &BackendHandler::loggingStateChanged, this, [this](bool) { this->updateBottomToolbar(); }); // to bool sto lambda pernietai apto signal
    connect(backend_handler, &BackendHandler::armedStateChanged, this, &ThrustStandGUI::updateArmedState);
    connect(backend_handler, &BackendHandler::experimentFinished, this, &ThrustStandGUI::onExperimentFinished);
    connect(backend_handler, &BackendHandler::requestSliderWindow, this, &ThrustStandGUI::open_slider_window);
    connect(graphic_timer, &QTimer::timeout, this, &ThrustStandGUI::graphicUpdates);

    auto* updater = new UpdateManager(this);
    connect(updater, &UpdateManager::errorOccurred, this, [this](const QString& err) {
        QMessageBox::warning(this, "Updater Error", err);
        });

    connect(updater, &UpdateManager::updateAvailable, this, [this, updater](const QString& ver, const QString& url) {
        // efoson yparxei update tha ginetai kapoio event
        create_updater_window(ver, url, updater);
    });
    updater->checkForUpdates();
}

ThrustStandGUI::~ThrustStandGUI()
{
    on_closing();
}

// SYSTEM

void ThrustStandGUI::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_F11) {
        if (isFullScreen()) showNormal();
        else showFullScreen();
    }
    else if (event->key() == Qt::Key_Escape && isFullScreen()) {
        showNormal();
    }
    else {
        QMainWindow::keyPressEvent(event);
    }
}

void ThrustStandGUI::set_colors() {
    QApplication::setStyle(QStyleFactory::create("Fusion"));

    QPalette darkPalette;
    darkPalette.setColor(QPalette::Window, QColor(53, 53, 53));
    darkPalette.setColor(QPalette::WindowText, Qt::white);
    darkPalette.setColor(QPalette::Base, QColor(25, 25, 25));
    darkPalette.setColor(QPalette::AlternateBase, QColor(53, 53, 53));
    darkPalette.setColor(QPalette::Text, Qt::white);
    darkPalette.setColor(QPalette::Button, QColor(53, 53, 53));
    darkPalette.setColor(QPalette::ButtonText, Qt::white);
    darkPalette.setColor(QPalette::Highlight, QColor(66, 134, 244));
    darkPalette.setColor(QPalette::HighlightedText, Qt::white);

    QApplication::setPalette(darkPalette);
}

void ThrustStandGUI::closeEvent(QCloseEvent* event) {
    on_closing();
    event->accept();
}

void ThrustStandGUI::on_closing() {
    backend_handler->running = false;
    backend_handler->logToFile(false);
    backend_handler->handleSerial(false);
    backend_handler->disconnect_mqtt();
}

// INTERFACE

void ThrustStandGUI::createMainScene() {
    graphic_timer->stop();

    auto& cfg = backend_handler->cfg;
    auto& mqttcfg = backend_handler->mqttcfg;
    auto& tel = backend_handler->tel;
    auto& cal = backend_handler->cal;

    if (centralWidget()) {
        firstIconButton = nullptr;
        secondIconButton = nullptr;
        thirdIconButton = nullptr;
        statusIconButton = nullptr;
        saveIconButton = nullptr;
        loggingIconButton = nullptr;
        stopMotorIconButton = nullptr;        
        controllerTuningIconButton = nullptr;
        delete centralWidget();
    }

    QWidget* centralWidget = new QWidget(this);
    centralWidget->setObjectName("CentralWidget");
    setCentralWidget(centralWidget);

    QString backgroundStyle = QString(
        "QWidget#CentralWidget {" "background-image: url(%1);"
        "background-position: center;""background-repeat: no-repeat;"
        "}").arg(MAINSCENE_BG);
    centralWidget->setStyleSheet(backgroundStyle);

    QVBoxLayout* mainVLayout = new QVBoxLayout(centralWidget);
    mainVLayout->setContentsMargins(0, 0, 0, 0);
    mainVLayout->setSpacing(0);

    QWidget* topSection = new QWidget(centralWidget);
    topSection->setStyleSheet("background: transparent;");

    QGridLayout* gridLayout = new QGridLayout(topSection);
    gridLayout->setContentsMargins(50, 35, 50, 20);
    gridLayout->setSpacing(20);

    const int TITLE_SIZE = 36;

    instantthrustGUI = new Containers("Instant Thrust", TITLE_SIZE, "white", tel.thrust, true, backend_handler, topSection);
    instantcurrentGUI = new Containers("Instant Current", TITLE_SIZE, "white", tel.current, true, backend_handler, topSection);
    instanttorqueGUI = new Containers("Instant Torque", TITLE_SIZE, "white", tel.torque, false, backend_handler, topSection);
    instantrpmGUI = new Containers("Instant RPM", TITLE_SIZE, "white", tel.rpm, false, backend_handler, topSection);
    instantthrottleGUI = new Containers("Instant Throttle", TITLE_SIZE, "white", static_cast<double>(tel.throttle), false, backend_handler, topSection);
    instantpowerGUI = new Containers("Instant Power", TITLE_SIZE, "white", tel.power, false, backend_handler, topSection);
    batteryWidget = new BatteryWidget("Instant Voltage", true, topSection, tel.voltage);

    double minV = bounds_map.value("Voltage").first;
    double maxV = bounds_map.value("Voltage").second;
    int initial_battery_pct = std::clamp(static_cast<int>((tel.voltage - minV) / (maxV - minV) * 100), 0, 100);
    batteryWidget->setPercentage(initial_battery_pct);

    gridLayout->addWidget(instantthrustGUI, 0, 0);
    gridLayout->addWidget(instanttorqueGUI, 0, 2);

    gridLayout->addWidget(instantcurrentGUI, 1, 0);
    gridLayout->addWidget(instantpowerGUI, 1, 2);

    gridLayout->addWidget(instantthrottleGUI, 2, 0);
    gridLayout->addWidget(instantrpmGUI, 2, 2);

    gridLayout->addWidget(batteryWidget, 0, 1, 3, 1);

    gridLayout->setColumnStretch(0, 3);
    gridLayout->setColumnStretch(1, 2);
    gridLayout->setColumnStretch(2, 3);

    gridLayout->setRowStretch(0, 1);
    gridLayout->setRowStretch(1, 1);
    gridLayout->setRowStretch(2, 1);

    mainVLayout->addWidget(topSection, 1);

    QFrame* bottomBar = createBottomToolbar();
    mainVLayout->addWidget(bottomBar);

    this->updateBottomToolbar();

    graphic_timer->start(GRAPHIC_UPDATES_REFRESH_RATE);

    if (backend_handler->get_function_mode() == "Experiment" && !backend_handler->experiment_running) {
        customizeExperiment();
    }
}

void ThrustStandGUI::createGraphScene() {
    QWidget* centralWidget = new QWidget(this);
    centralWidget->setObjectName("CentralWidget");
    setCentralWidget(centralWidget);

    QString backgroundStyle = QString(
        "QWidget#CentralWidget {"
        "background-image: url(%1);"
        "background-position: center;"
        "background-repeat: no-repeat;"
        "}").arg(MAINSCENE_BG);
    centralWidget->setStyleSheet(backgroundStyle);

    QVBoxLayout* mainVLayout = new QVBoxLayout(centralWidget);
    mainVLayout->setContentsMargins(0, 0, 0, 0);
    mainVLayout->setSpacing(0);

    QWidget* chartsArea = new QWidget(centralWidget);
    chartsArea->setStyleSheet("background: transparent;");

    QGridLayout* chartsGrid = new QGridLayout(chartsArea);
    chartsGrid->setContentsMargins(40, 30, 40, 20);
    chartsGrid->setSpacing(24);

    voltageGraph = new GraphContainer("Instant Voltage", "V", chartsArea);
    currentGraph = new GraphContainer("Instant Current", "A", chartsArea);
    powerGraph = new GraphContainer("Instant Power", "W", chartsArea);
    thrustGraph = new GraphContainer("Instant Thrust", "N", chartsArea);
    throttleGraph = new GraphContainer("Instant Throttle", "%", chartsArea);
    rpmGraph = new GraphContainer("Instant RPM", "rpm", chartsArea);

    voltageGraph->setFullData(timeHistory, voltageHistory);
    currentGraph->setFullData(timeHistory, currentHistory);
    powerGraph->setFullData(timeHistory, powerHistory);
    thrustGraph->setFullData(timeHistory, thrustHistory);
    throttleGraph->setFullData(timeHistory, throttleHistory);
    rpmGraph->setFullData(timeHistory, rpmHistory);

    chartsGrid->addWidget(voltageGraph, 0, 0);
    chartsGrid->addWidget(currentGraph, 1, 0);
    chartsGrid->addWidget(powerGraph, 2, 0);
    chartsGrid->addWidget(thrustGraph, 0, 1);
    chartsGrid->addWidget(throttleGraph, 1, 1);
    chartsGrid->addWidget(rpmGraph, 2, 1);

    for (int r = 0; r < 3; ++r) chartsGrid->setRowStretch(r, 1);
    chartsGrid->setColumnStretch(0, 1);
    chartsGrid->setColumnStretch(1, 1);

    mainVLayout->addWidget(chartsArea, 1);

    QFrame* bottomBar = createBottomToolbar();
    mainVLayout->addWidget(bottomBar);

    if (graphic_timer && !graphic_timer->isActive()) {
        graphic_timer->start(GRAPHIC_UPDATES_REFRESH_RATE);
    }
}

void ThrustStandGUI::changeScene() {
    if (lastSceneChange.isValid() && lastSceneChange.elapsed() < 100) {
        return;
    }
    lastSceneChange.start();

    if (graphic_timer) graphic_timer->stop();

    if (current_scene == "MAIN") {
        current_scene = "GRAPH";
        this->createGraphScene();

        instantthrustGUI = nullptr;
        instantcurrentGUI = nullptr;
        instanttorqueGUI = nullptr;
        instantrpmGUI = nullptr;
        instantthrottleGUI = nullptr;
        instantpowerGUI = nullptr;
        batteryWidget = nullptr;
    }
    else if (current_scene == "GRAPH") {
        current_scene = "MAIN";
        this->createMainScene();

        voltageGraph = nullptr;
        currentGraph = nullptr;
        powerGraph = nullptr;
        thrustGraph = nullptr;
        throttleGraph = nullptr;
        rpmGraph = nullptr;
    }

    this->updateBottomToolbar();
}

void ThrustStandGUI::graphicUpdates() {
    if (!backend_handler->process_begin) return;

    const auto& tel = backend_handler->tel;

    double currentTime = graphtimeCounter + (static_cast<double>(GRAPHIC_UPDATES_REFRESH_RATE) / 1000.0);
    graphtimeCounter = currentTime;

    auto appendData = [&](QVector<double>& buffer, double value) {
        buffer.append(value); if (buffer.size() > MAX_POINTS) buffer.removeFirst(); };

    timeHistory.append(currentTime);
    if (timeHistory.size() > MAX_POINTS) timeHistory.removeFirst();

    double throttle_percentage = backend_handler->getThrottlePercentage(tel.throttle);

    appendData(thrustHistory, tel.thrust);
    appendData(rpmHistory, tel.rpm);
    appendData(voltageHistory, tel.voltage);
    appendData(currentHistory, tel.current);
    appendData(powerHistory, tel.power);
    appendData(throttleHistory, throttle_percentage);

    if (current_scene == "MAIN" && instantthrustGUI != nullptr) {
        instantthrustGUI->updateData(tel.thrust);
        instantcurrentGUI->updateData(tel.current);
        instanttorqueGUI->updateData(tel.torque);
        instantthrottleGUI->updateData(static_cast<double>(tel.throttle));
        instantrpmGUI->updateData(tel.rpm);
        instantpowerGUI->updateData(tel.power);

        if (batteryWidget) {
            double minV = bounds_map.value("Voltage").first;
            double maxV = bounds_map.value("Voltage").second;

            int pct = 0;
            pct = std::clamp(static_cast<int>((tel.voltage - minV) / (maxV - minV) * 100.0), 0, 100);
            batteryWidget->setPercentage(pct);
            batteryWidget->setVoltage(tel.voltage);
        }

    }
    else if (current_scene == "GRAPH" && thrustGraph != nullptr) {
        thrustGraph->addDataPoint(graphtimeCounter, tel.thrust);
        rpmGraph->addDataPoint(graphtimeCounter, tel.rpm);
        voltageGraph->addDataPoint(graphtimeCounter, tel.voltage);
        currentGraph->addDataPoint(graphtimeCounter, tel.current);
        powerGraph->addDataPoint(graphtimeCounter, tel.power);
        throttleGraph->addDataPoint(graphtimeCounter, throttle_percentage);
    }
}

QFrame* ThrustStandGUI::createBottomToolbar() {
    QFrame* toolbarFrame = new QFrame();
    toolbarFrame->setObjectName("BottomToolbar");
    toolbarFrame->setFixedHeight(100);
    toolbarFrame->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    toolbarFrame->setStyleSheet(
        "QFrame#BottomToolbar {"
        "   background-color: rgba(8, 14, 28, 230);"
        "   border-top: 1px solid rgba(255, 255, 255, 40);"
        "   border-bottom: none; border-left: none; border-right: none;"
        "}"
    );

    QHBoxLayout* toolbarLayout = new QHBoxLayout(toolbarFrame);
    toolbarLayout->setContentsMargins(20, 0, 20, 0);
    toolbarLayout->setSpacing(10);

    auto createIcon = [&](const QString& iconPath, IconType type) {
        QPushButton* btn = new QPushButton();
        btn->setFixedSize(90, 90);
        btn->setIcon(QIcon(iconPath));
        btn->setIconSize(QSize(70, 70));
        btn->setCursor(Qt::PointingHandCursor);
        btn->setStyleSheet(
            "QPushButton { background: transparent; border: none; border-radius: 18px; }"
            "QPushButton:hover { background-color: rgba(255, 255, 255, 28); }"
            "QPushButton:pressed { background-color: rgba(255, 255, 255, 50); }"
        );

        switch (type) {
        case Mode:
            firstIconButton = btn;
            QObject::connect(btn, &QPushButton::clicked, this, [this]() {
                backend_handler->playAudio(backend_handler->audio_click_sfx_volume, "MainClick");
                this->changeFunctionMode();
                });
            break;
        case Scene:
            secondIconButton = btn;
            QObject::connect(btn, &QPushButton::clicked, this, [this]() {
                backend_handler->playAudio(backend_handler->audio_click_sfx_volume, "MainClick");
                this->changeScene();
                });
            break;
        case EscapeExperiment:
            thirdIconButton = btn;
            QObject::connect(btn, &QPushButton::clicked, this, [this]() {
                backend_handler->playAudio(backend_handler->audio_click_sfx_volume, "MainClick");
                this->escapeExperiment();
                });
            break;
        case Settings:
            QObject::connect(btn, &QPushButton::clicked, this, [this]() {
                backend_handler->playAudio(backend_handler->audio_click_sfx_volume, "MainClick");
                this->chooseSettings();
                });
            break;
        case Calibration:
            QObject::connect(btn, &QPushButton::clicked, this, [this]() {
                backend_handler->playAudio(backend_handler->audio_click_sfx_volume, "MainClick");
                this->calibrate_parameters_window();
                });
            break;
        case Propeller:
            QObject::connect(btn, &QPushButton::clicked, this, [this]() {
                backend_handler->playAudio(backend_handler->audio_click_sfx_volume, "MainClick");
                this->inspect_propeller_logs_window();
                });
            break;
        case Logging:
            loggingIconButton = btn;
            QObject::connect(btn, &QPushButton::clicked, this, [this]() {
                this->updateBottomToolbar();
                });
            break;
        case Tuning:
            controllerTuningIconButton = btn;
            QObject::connect(btn, &QPushButton::clicked, this, [this]() {
                backend_handler->playAudio(backend_handler->audio_click_sfx_volume, "MainClick");
                this->tune_controller_window();
                });
            break;
        case StopMotor:
            stopMotorIconButton = btn;
            QObject::connect(btn, &QPushButton::clicked, this, [this]() {
                backend_handler->playAudio(backend_handler->audio_click_sfx_volume, "MainClick");
                this->stopMotor();
                });
            break;
        case Status:
            statusIconButton = btn;
            break;
        case Save:
            saveIconButton = btn;
            QObject::connect(btn, &QPushButton::clicked, this, [this]() {
                if (backend_handler->unsaved_settings_changes) {
                    backend_handler->playAudio(backend_handler->audio_click_sfx_volume, "MainClick");
                    this->saveSettings();
                }
                });
            break;
        }

        return btn;
        };

    toolbarLayout->addWidget(createIcon(first_icon_path, Mode));
    toolbarLayout->addWidget(createIcon(second_icon_path, Scene));
    toolbarLayout->addWidget(createIcon(third_icon_path, EscapeExperiment));
    toolbarLayout->addWidget(createIcon(controller_tuning_icon_path, Tuning));
    toolbarLayout->addWidget(createIcon(CALIBRATIONICONPATH, Calibration));
    toolbarLayout->addWidget(createIcon(PROPELLERICONPATH, Propeller));
    toolbarLayout->addWidget(createIcon(stop_motor_icon_path, StopMotor));
    toolbarLayout->addWidget(createIcon(status_icon_path, Status));
    toolbarLayout->addWidget(createIcon(logging_icon_path, Logging));
    controllerIndicator = new QLabel();
    controllerIndicator->setObjectName("ControllerPill");
    controllerIndicator->setAlignment(Qt::AlignCenter);
    controllerIndicator->setFixedHeight(36);
    controllerIndicator->setMinimumWidth(170);
    controllerIndicator->setToolTip("Active controller");
    controllerIndicator->setStyleSheet(
        "QLabel#ControllerPill {"
        "  background: rgba(30,144,255,28); color: #7dc3ff;"
        "  border: 1px solid rgba(30,144,255,120); border-radius: 18px;"
        "  padding: 0 16px; font-family: 'Segoe UI'; font-size: 14px; font-weight: 700;"
        "}");
    toolbarLayout->addSpacing(8);
    toolbarLayout->addWidget(controllerIndicator);
    updateControllerIndicator();

    toolbarLayout->addStretch(2);

    auto createBottomButton = [&](const QString& text, std::function<void()> callback) {
        QPushButton* btn = new QPushButton(text);
        btn->setFixedHeight(52);
        btn->setMinimumWidth(150);
        btn->setMaximumWidth(text == "Choose Log Location" ? 290 : 250);
        btn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setStyleSheet(QString(
            "QPushButton {"
            "   background-color: rgba(255, 255, 255, 12);"
            "   color: #e2e8f0;"
            "   border: 1px solid rgba(255, 255, 255, 70);"
            "   border-radius: 26px;"
            "   padding: 0 14px;"
            "   font-family: 'Segoe UI'; font-size: 18px; font-weight: 600;"
            "}"
            "QPushButton:hover { background-color: rgba(30, 144, 255, 60); border-color: %1; color: white; }"
            "QPushButton:pressed { background-color: rgba(30, 144, 255, 110); }"
        ).arg(THEME_COLOR));
        QObject::connect(btn, &QPushButton::clicked, this, [this, callback]() {
            backend_handler->playAudio(backend_handler->audio_click_sfx_volume, "MainClick");
            callback();
            });
        return btn;
        };

    toolbarLayout->addWidget(createBottomButton("Open Log File", [this]() { backend_handler->openLogFile(); }));
    toolbarLayout->addWidget(createBottomButton("Choose Log Location", [this]() { backend_handler->chooseLogLocation(); }));
    toolbarLayout->addWidget(createBottomButton("Serial Control", [this]() { this->serial_control_window(); }));
    toolbarLayout->addWidget(createIcon(save_icon_path, Save));
    toolbarLayout->addWidget(createIcon(SETTINGSICONPATH, Settings));

    return toolbarFrame;
}

void ThrustStandGUI::updateBottomToolbar() {
    if (current_scene == "GRAPH") second_icon_path = HOMEICONPATH;
    else second_icon_path = GRAPHICONPATH;

    if (backend_handler->experiment_running) third_icon_path = EXPERIMENT_RUNNING_ICONPATH;
    else third_icon_path = EXPERIMENT_NOT_RUNNING_ICONPATH;

    if (backend_handler->is_armed) status_icon_path = ARMED_ICONPATH;
    else status_icon_path = DISARMED_ICONPATH;

    if (backend_handler->unsaved_settings_changes) save_icon_path = SAVEICONPATH;
    else save_icon_path = SAVEICON_LOW_OPACITY_PATH;

    if (backend_handler->write_logs) logging_icon_path = LOGGING_ON_ICONPATH;
    else logging_icon_path = LOGGING_OFF_ICONPATH;

    if (firstIconButton) {
        first_icon_path = (backend_handler->get_function_mode() == "Basic") ? BASIC_MODE_ICONPATH : EXPERIMENT_MODE_ICONPATH;
        firstIconButton->setIcon(QIcon(first_icon_path));
    }
    if (secondIconButton) secondIconButton->setIcon(QIcon(second_icon_path));
    if (thirdIconButton) thirdIconButton->setIcon(QIcon(third_icon_path));
    if (statusIconButton) statusIconButton->setIcon(QIcon(status_icon_path));
    if (saveIconButton) saveIconButton->setIcon(QIcon(save_icon_path));
    if (loggingIconButton) loggingIconButton->setIcon(QIcon(logging_icon_path));

    updateControllerIndicator();
}

void ThrustStandGUI::updateControllerIndicator() {
    if (!controllerIndicator || !backend_handler) return;

    Controller* current_controller = (backend_handler->experiment_running && backend_handler->experiment_controller)
        ? backend_handler->experiment_controller : backend_handler->selected_controller;

    QString name = backend_handler->registered_controllers.key(current_controller, selected_controller_name);
    QString text = "●  " + name.toUpper();
    if (!backend_handler->active_preset_name.isEmpty()) {
        text += "  ·  " + backend_handler->active_preset_name;
    }

    if (controllerIndicator->text() != text) {
        controllerIndicator->setText(text);
    }
}

// WINDOWS

void ThrustStandGUI::open_slider_window() {
    if (backend_handler->experiment_running) {
        backend_handler->playAudio(backend_handler->audio_click_sfx_volume, "TurnOffExperimentFirst");
        return;
    }

    backend_handler->playAudio(backend_handler->audio_click_sfx_volume, "MainClick");

    const QString currentMode = backend_handler->getMode();
    const bool isManual = (currentMode == "MANUAL");
    const auto& cfg = backend_handler->cfg;
    const auto& tel = backend_handler->tel;

    QDialog slider_window(this, Qt::Window);
    slider_window.setObjectName("ModernDialog");
    slider_window.setWindowTitle(currentMode + " Mode Configuration");
    slider_window.setFixedSize(620, 400);
    slider_window.setAttribute(Qt::WA_StyledBackground, true);
    slider_window.setWindowIcon(QIcon(ICONPATH));
    slider_window.setStyleSheet(DIALOG_STYLE);

    QVBoxLayout* layout = new QVBoxLayout(&slider_window);
    layout->setContentsMargins(36, 30, 36, 30);
    layout->setSpacing(14);

    QLabel* title_label = new QLabel(isManual ? "SET THROTTLE" : "SET RPM", &slider_window);
    title_label->setObjectName("DialogHeader");
    QFont hf("Segoe UI", 15, QFont::DemiBold);
    hf.setLetterSpacing(QFont::AbsoluteSpacing, 3);
    title_label->setFont(hf);
    title_label->setAlignment(Qt::AlignCenter);
    layout->addWidget(title_label);

    QLabel* slider_value_label = new QLabel(&slider_window);
    slider_value_label->setFont(QFont("Segoe UI", 40, QFont::Bold));
    slider_value_label->setAlignment(Qt::AlignCenter);
    slider_value_label->setStyleSheet(QString("color: %1; background: transparent; border: none;").arg(THEME_COLOR));
    slider_value_label->setMinimumHeight(70);
    layout->addWidget(slider_value_label);

    layout->addSpacing(6);

    QSlider* slider = new QSlider(Qt::Horizontal, &slider_window);
    slider->setSingleStep(1);
    slider->setMinimumHeight(36);
    slider->setCursor(Qt::PointingHandCursor);

    QLineEdit* value_type_input_field = new QLineEdit(&slider_window);
    value_type_input_field->setFixedSize(130, 40);
    value_type_input_field->setAlignment(Qt::AlignCenter);

    if (isManual) {
        slider->setRange(cfg.min_throttle, cfg.max_throttle);
        slider->setValue(std::clamp(static_cast<int>(tel.throttle), cfg.min_throttle, cfg.max_throttle));
        value_type_input_field->setValidator(new QDoubleValidator(static_cast<double>(cfg.min_throttle), static_cast<double>(cfg.max_throttle), 1, value_type_input_field));
    }
    else {
        slider->setRange(0, cfg.max_rpm);
        slider->setValue(std::clamp(static_cast<int>(backend_handler->getTargetRpm()), 0, static_cast<int>(cfg.max_rpm)));
        value_type_input_field->setValidator(new QDoubleValidator(0, static_cast<double>(cfg.max_rpm), 1, value_type_input_field));
    }

    layout->addWidget(slider);

    auto makeEndLabel = [&slider_window](const QString& text, Qt::Alignment al) {
        QLabel* l = new QLabel(text, &slider_window);
        l->setObjectName("SectionLabel");
        l->setFont(QFont("Segoe UI", 10, QFont::DemiBold));
        l->setAlignment(al);
        return l;
        };
    const QString unitText = isManual ? "us" : "rpm";

    QHBoxLayout* endsRow = new QHBoxLayout();
    endsRow->addWidget(makeEndLabel(QString::number(slider->minimum()) + " " + unitText, Qt::AlignLeft | Qt::AlignVCenter));
    endsRow->addStretch();
    endsRow->addWidget(makeEndLabel(QString::number(slider->maximum()) + " " + unitText, Qt::AlignRight | Qt::AlignVCenter));
    layout->addLayout(endsRow);

    layout->addStretch();

    QHBoxLayout* inputRow = new QHBoxLayout();
    inputRow->setSpacing(10);
    inputRow->addStretch();

    QLabel* inputCaption = new QLabel("VALUE", &slider_window);
    inputCaption->setObjectName("SectionLabel");
    QFont cf("Segoe UI", 10, QFont::DemiBold);
    cf.setLetterSpacing(QFont::AbsoluteSpacing, 2);
    inputCaption->setFont(cf);

    QLabel* inputUnit = new QLabel(unitText, &slider_window);
    inputUnit->setObjectName("SectionLabel");
    inputUnit->setFont(QFont("Segoe UI", 11, QFont::DemiBold));

    inputRow->addWidget(inputCaption);
    inputRow->addWidget(value_type_input_field);
    inputRow->addWidget(inputUnit);
    inputRow->addStretch();
    layout->addLayout(inputRow);

    QObject::connect(slider, &QSlider::valueChanged, &slider_window, [this, slider_value_label, value_type_input_field, isManual](int val) {
        value_type_input_field->setText(QString::number(val));

        if (isManual) {
            double pct = qMax(0.0, backend_handler->getThrottlePercentage(val));
            slider_value_label->setText(QString::number(pct, 'f', 2) + " %");
        }
        else {
            slider_value_label->setText(QString::number(val) + " rpm");
        }

        backend_handler->applySliderControlValue(val);
        });

    QObject::connect(value_type_input_field, &QLineEdit::returnPressed, &slider_window, [slider, value_type_input_field]() {
        bool ok;
        double newValue = value_type_input_field->text().toDouble(&ok);
        if (ok && newValue >= slider->minimum() && newValue <= slider->maximum()) {
            slider->setValue(qRound(newValue));
        }
        else {
            value_type_input_field->setText(QString::number(slider->value()));
        }
        });

    value_type_input_field->setText(QString::number(slider->value()));
    if (isManual) {
        double pct = qMax(0.0, backend_handler->getThrottlePercentage(slider->value()));
        slider_value_label->setText(QString::number(pct, 'f', 2) + " %");
    }
    else {
        slider_value_label->setText(QString::number(backend_handler->getTargetRpm(), 'f', 0) + " rpm");
    }

    slider_window.exec();
}

void ThrustStandGUI::calibrate_parameters_window() {
    auto& cal = backend_handler->cal;

    QWidget* cal_window = new QWidget(nullptr, Qt::Window);
    cal_window->setObjectName("ModernDialog");
    cal_window->setWindowTitle("Sensor Calibration");
    cal_window->setMinimumSize(640, 1010);
    cal_window->setWindowModality(Qt::ApplicationModal);
    cal_window->setAttribute(Qt::WA_DeleteOnClose);
    cal_window->setAttribute(Qt::WA_StyledBackground, true);
    cal_window->setWindowIcon(QIcon(ICONPATH));
    cal_window->setStyleSheet(DIALOG_STYLE);

    QVBoxLayout* mainLayout = new QVBoxLayout(cal_window);
    mainLayout->setContentsMargins(32, 16, 32, 16);
    mainLayout->setSpacing(5);

    auto makeSectionLabel = [cal_window](const QString& text) {
        QLabel* l = new QLabel(text, cal_window);
        l->setObjectName("SectionLabel");
        QFont f("Segoe UI", 9, QFont::DemiBold);
        f.setLetterSpacing(QFont::AbsoluteSpacing, 1.5);
        l->setFont(f);
        return l;
        };

    auto makeGroupTitle = [cal_window](const QString& text) {
        QLabel* l = new QLabel(text, cal_window);
        l->setObjectName("DialogHeader");
        QFont f("Segoe UI", 12, QFont::DemiBold);
        f.setLetterSpacing(QFont::AbsoluteSpacing, 2.5);
        l->setFont(f);
        return l;
        };

    auto makeHint = [cal_window](const QString& text) {
        QLabel* l = new QLabel(text, cal_window);
        l->setObjectName("HintLabel");
        l->setWordWrap(true);
        return l;
        };

    auto makeDivider = [cal_window]() {
        QFrame* line = new QFrame(cal_window);
        line->setFixedHeight(1);
        line->setStyleSheet("background-color: rgba(255,255,255,40); border: none;");
        return line;
        };

    auto makeNumberField = [cal_window](double value, int decimals) {
        QLineEdit* e = new QLineEdit(QString::number(value, 'f', decimals), cal_window);
        e->setMinimumHeight(34);
        QDoubleValidator* v = new QDoubleValidator(-10000000.0, 10000000.0, 10, e);
        v->setNotation(QDoubleValidator::StandardNotation);
        v->setLocale(QLocale::c());
        e->setValidator(v);
        return e;
        };

    auto makeActionBtn = [cal_window](const QString& text) {
        QPushButton* b = new QPushButton(text, cal_window);
        b->setMinimumHeight(34);
        b->setCursor(Qt::PointingHandCursor);
        return b;
        };

    // --- Header & Status ---
    QLabel* header = new QLabel("SENSOR CALIBRATION (PC-SIDE)", cal_window);
    header->setObjectName("DialogHeader");
    QFont hf("Segoe UI", 14, QFont::DemiBold);
    hf.setLetterSpacing(QFont::AbsoluteSpacing, 3);
    header->setFont(hf);
    header->setAlignment(Qt::AlignCenter);
    mainLayout->addWidget(header);

    QLabel* statusLabel = makeHint("Thrust: Tare (0g) → Calibrate  |  Torque: Mount arm l → Tare (0g) → Calibrate");
    statusLabel->setAlignment(Qt::AlignCenter);
    mainLayout->addWidget(statusLabel);
    mainLayout->addSpacing(4);

    // =========== CURRENT ===========
    mainLayout->addWidget(makeGroupTitle("CURRENT"));

    QCheckBox* checkManualCurrent = new QCheckBox("Enable PC-Side Current Calibration", cal_window);
    checkManualCurrent->setChecked(cal.manual_current_calibration);
    checkManualCurrent->setCursor(Qt::PointingHandCursor);
    mainLayout->addWidget(checkManualCurrent);

    mainLayout->addWidget(makeSectionLabel("SELECTED LSB (A/BIT)"));
    QLineEdit* editLsbSelected = makeNumberField(cal.current_lsb_user_selected, 8);
    mainLayout->addWidget(editLsbSelected);
    mainLayout->addWidget(makeHint(QString("ESP/Arduino default LSB: %1")
        .arg(cal.current_lsb_user_esp, 0, 'f', 8)));

    mainLayout->addSpacing(4);
    mainLayout->addWidget(makeDivider());
    mainLayout->addSpacing(4);

    // =========== THRUST (L2 + TORQUE CROSS-TALK) ===========
    mainLayout->addWidget(makeGroupTitle("THRUST (L2 + TORQUE CROSS-TALK)"));

    QCheckBox* checkManualThrust = new QCheckBox("Enable PC-Side Thrust Calibration", cal_window);
    checkManualThrust->setChecked(cal.manual_thrust_calibration);
    checkManualThrust->setCursor(Qt::PointingHandCursor);
    mainLayout->addWidget(checkManualThrust);

    QCheckBox* checkThrustLut = new QCheckBox("Enable Post-Calibration Error Correction (LUT)", cal_window);
    checkThrustLut->setChecked(cal.enable_thrust_lut);
    checkThrustLut->setCursor(Qt::PointingHandCursor);
    mainLayout->addWidget(checkThrustLut);

    mainLayout->addWidget(makeSectionLabel("THRUST TARE OFFSET AT 0g (L2 RAW)"));
    QHBoxLayout* thrustTareRow = new QHBoxLayout();
    QLineEdit* editTareNewtonOffset = makeNumberField(cal.tare_thrust_offset, 1);
    QPushButton* btnTareThrust = makeActionBtn("Tare Thrust (0g)");
    thrustTareRow->addWidget(editTareNewtonOffset, 2);
    thrustTareRow->addWidget(btnTareThrust, 1);
    mainLayout->addLayout(thrustTareRow);

    mainLayout->addWidget(makeSectionLabel("LIVE CALIBRATION (KNOWN WEIGHT IN GRAMS)"));
    QHBoxLayout* thrustCalRow = new QHBoxLayout();
    QLineEdit* editThrustKnownWeight = makeNumberField(1000.0, 1);
    editThrustKnownWeight->setPlaceholderText("Weight (g)");
    QPushButton* btnCalThrust = makeActionBtn("Calibrate Thrust");
    thrustCalRow->addWidget(editThrustKnownWeight, 2);
    thrustCalRow->addWidget(btnCalThrust, 1);
    mainLayout->addLayout(thrustCalRow);

    QHBoxLayout* thrustFactorDirLabels = new QHBoxLayout();
    thrustFactorDirLabels->addWidget(makeSectionLabel("THRUST FACTOR (STEPS/G)"), 2);
    thrustFactorDirLabels->addWidget(makeSectionLabel("CROSS-TALK A1 (L1+L3)"), 2);
    thrustFactorDirLabels->addWidget(makeSectionLabel("DIRECTION"), 1);
    mainLayout->addLayout(thrustFactorDirLabels);

    QHBoxLayout* thrustFactorDirRow = new QHBoxLayout();
    QLineEdit* editThrustCalibrationFactor = makeNumberField(cal.thrust_calibration_factor, 6);
    QLineEdit* editA1 = makeNumberField(cal.mat_A1, 8);
    QComboBox* comboDirection = new QComboBox(cal_window);
    comboDirection->setMinimumHeight(34);
    comboDirection->addItem("Standard (1.0)", 1.0);
    comboDirection->addItem("Inverted (-1.0)", -1.0);
    comboDirection->setCurrentIndex((cal.direction_sign > 0) ? 0 : 1);
    thrustFactorDirRow->addWidget(editThrustCalibrationFactor, 2);
    thrustFactorDirRow->addWidget(editA1, 2);
    thrustFactorDirRow->addWidget(comboDirection, 1);
    mainLayout->addLayout(thrustFactorDirRow);

    mainLayout->addSpacing(4);
    mainLayout->addWidget(makeDivider());
    mainLayout->addSpacing(4);

    // =========== TEST BENCH GEOMETRY ===========
    mainLayout->addWidget(makeGroupTitle("TEST BENCH GEOMETRY"));

    QHBoxLayout* geomLabels = new QHBoxLayout();
    geomLabels->addWidget(makeSectionLabel("CELL OFFSET a (cm)"), 1);
    geomLabels->addWidget(makeSectionLabel("CALIBRATION ARM l (cm)"), 1);
    geomLabels->addWidget(makeSectionLabel("LENGTH FACTOR K"), 1);
    mainLayout->addLayout(geomLabels);

    QHBoxLayout* geomRow = new QHBoxLayout();
    QLineEdit* editGeomA = makeNumberField(cal.geom_a_cm, 2);
    QLineEdit* editGeomL = makeNumberField(cal.geom_l_cm, 2);

    QLabel* labelK = new QLabel(cal_window);
    labelK->setObjectName("HintLabel");
    labelK->setAlignment(Qt::AlignCenter);
    labelK->setMinimumHeight(34);

    geomRow->addWidget(editGeomA, 1);
    geomRow->addWidget(editGeomL, 1);
    geomRow->addWidget(labelK, 1);
    mainLayout->addLayout(geomRow);

    auto updateKLabel = [editGeomA, editGeomL, labelK]() {
        double a = editGeomA->text().toDouble();
        double l = editGeomL->text().toDouble();
        if (l <= a || (l + a) == 0.0) {
            labelK->setText("Invalid (l > a)");
            labelK->setStyleSheet("color: #ff5555; font-weight: bold;");
        }
        else {
            double K = (l - a) / (l + a);
            labelK->setText(QString("K = %1").arg(K, 0, 'f', 4));
            labelK->setStyleSheet("color: #50fa7b; font-weight: bold;");
        }
        };

    updateKLabel();
    connect(editGeomA, &QLineEdit::textChanged, cal_window, updateKLabel);
    connect(editGeomL, &QLineEdit::textChanged, cal_window, updateKLabel);

    mainLayout->addSpacing(4);
    mainLayout->addWidget(makeDivider());
    mainLayout->addSpacing(4);

    // =========== TORQUE (L1, L3 + L2 CROSS-TALK) ===========
    mainLayout->addWidget(makeGroupTitle("TORQUE (L1, L3 + THRUST CROSS-TALK)"));

    QCheckBox* checkManualTorque = new QCheckBox("Enable PC-Side Torque Calibration", cal_window);
    checkManualTorque->setChecked(cal.manual_torque_calibration);
    checkManualTorque->setCursor(Qt::PointingHandCursor);
    mainLayout->addWidget(checkManualTorque);

    mainLayout->addWidget(makeSectionLabel("TORQUE TARE OFFSETS AT 0g WITH ARM l (L1  |  L3)"));
    QHBoxLayout* torqueTareRow = new QHBoxLayout();
    QLineEdit* editTareL1 = makeNumberField(cal.tare_l1, 1);
    QLineEdit* editTareL3 = makeNumberField(cal.tare_l3, 1);
    QPushButton* btnTareTorque = makeActionBtn("Tare Torque (0g)");
    torqueTareRow->addWidget(editTareL1, 1);
    torqueTareRow->addWidget(editTareL3, 1);
    torqueTareRow->addWidget(btnTareTorque, 1);
    mainLayout->addLayout(torqueTareRow);

    mainLayout->addWidget(makeSectionLabel("LIVE CALIBRATION ON ARM l (KNOWN WEIGHT IN GRAMS)"));
    QHBoxLayout* torqueCalRow = new QHBoxLayout();
    QLineEdit* editTorqueKnownWeight = makeNumberField(500.0, 1);
    editTorqueKnownWeight->setPlaceholderText("Weight (g)");
    QPushButton* btnCalTorque = makeActionBtn("Calibrate Torque");
    torqueCalRow->addWidget(editTorqueKnownWeight, 2);
    torqueCalRow->addWidget(btnCalTorque, 1);
    mainLayout->addLayout(torqueCalRow);

    QHBoxLayout* torqueMatLabels = new QHBoxLayout();
    torqueMatLabels->addWidget(makeSectionLabel("TORQUE COEFF B1 (K·L1 + L3)"), 2);
    torqueMatLabels->addWidget(makeSectionLabel("CROSS-TALK COEFF B2 (L2)"), 2);
    torqueMatLabels->addWidget(makeSectionLabel("DIRECTION"), 1);
    mainLayout->addLayout(torqueMatLabels);

    QHBoxLayout* torqueMatRow = new QHBoxLayout();
    QLineEdit* editB1 = makeNumberField(cal.mat_B1, 8);
    QLineEdit* editB2 = makeNumberField(cal.mat_B2, 8);
    QComboBox* comboTorqueDirection = new QComboBox(cal_window);
    comboTorqueDirection->setMinimumHeight(34);
    comboTorqueDirection->addItem("Standard (1.0)", 1.0);
    comboTorqueDirection->addItem("Inverted (-1.0)", -1.0);
    comboTorqueDirection->setCurrentIndex((cal.torque_direction_sign > 0) ? 0 : 1);
    torqueMatRow->addWidget(editB1, 2);
    torqueMatRow->addWidget(editB2, 2);
    torqueMatRow->addWidget(comboTorqueDirection, 1);
    mainLayout->addLayout(torqueMatRow);

    mainLayout->addSpacing(6);
    mainLayout->addWidget(makeDivider());
    mainLayout->addSpacing(4);

    // =========== LIVE SERIAL MONITOR (RAW + CALIBRATED) ===========
    QFrame* liveFrame = new QFrame(cal_window);
    liveFrame->setStyleSheet(
        "QFrame { background-color: rgba(255, 255, 255, 12); "
        "border: 1px solid rgba(255, 255, 255, 35); border-radius: 8px; }"
        "QLabel { border: none; background: transparent; }"
    );
    QGridLayout* liveGrid = new QGridLayout(liveFrame);
    liveGrid->setContentsMargins(12, 8, 12, 8);
    liveGrid->setHorizontalSpacing(10);
    liveGrid->setVerticalSpacing(4);

    auto makeLiveKey = [liveFrame](const QString& text) {
        QLabel* l = new QLabel(text, liveFrame);
        l->setStyleSheet("color: #9aa0a6; font-size: 11px; font-weight: bold;");
        return l;
        };

    auto makeLiveVal = [liveFrame](const QString& color) {
        QLabel* l = new QLabel("--", liveFrame);
        l->setStyleSheet(QString("color: %1; font-family: Consolas, monospace; font-size: 13px; font-weight: bold;").arg(color));
        return l;
        };

    QLabel* lblLiveL1 = makeLiveVal("#e8eaed");
    QLabel* lblLiveL2 = makeLiveVal("#e8eaed");
    QLabel* lblLiveL3 = makeLiveVal("#e8eaed");
    QLabel* lblLiveThrust = makeLiveVal("#50fa7b");
    QLabel* lblLiveTorque = makeLiveVal("#ffb86c");

    liveGrid->addWidget(makeLiveKey("RAW L1:"), 0, 0);
    liveGrid->addWidget(lblLiveL1, 0, 1);
    liveGrid->addWidget(makeLiveKey("RAW L2:"), 0, 2);
    liveGrid->addWidget(lblLiveL2, 0, 3);
    liveGrid->addWidget(makeLiveKey("RAW L3:"), 0, 4);
    liveGrid->addWidget(lblLiveL3, 0, 5);

    liveGrid->addWidget(makeLiveKey("THRUST:"), 1, 0);
    liveGrid->addWidget(lblLiveThrust, 1, 1, 1, 2);
    liveGrid->addWidget(makeLiveKey("TORQUE:"), 1, 3);
    liveGrid->addWidget(lblLiveTorque, 1, 4, 1, 2);

    mainLayout->addWidget(liveFrame);

    mainLayout->addStretch();

    // --- Apply ---
    QPushButton* btnConfirm = new QPushButton("Apply & Save Calibration", cal_window);
    btnConfirm->setObjectName("PrimaryButton");
    btnConfirm->setFixedHeight(44);
    btnConfirm->setCursor(Qt::PointingHandCursor);
    mainLayout->addWidget(btnConfirm);

    // LIVE MONITOR TIMER (10 Hz)
    QTimer* liveTimer = new QTimer(cal_window);
    connect(liveTimer, &QTimer::timeout, cal_window,
        [&cal, lblLiveL1, lblLiveL2, lblLiveL3, lblLiveThrust, lblLiveTorque,
        checkThrustLut, editTareNewtonOffset, editThrustCalibrationFactor, editA1, comboDirection,
        editGeomA, editGeomL, editTareL1, editTareL3, editB1, editB2, comboTorqueDirection]() {

            double rL1 = cal.last_raw_l1;
            double rL2 = cal.last_raw_thrust;
            double rL3 = cal.last_raw_l3;

            lblLiveL1->setText(QString::number(rL1, 'f', 1));
            lblLiveL2->setText(QString::number(rL2, 'f', 1));
            lblLiveL3->setText(QString::number(rL3, 'f', 1));

            double dL1 = rL1 - editTareL1->text().toDouble();
            double dL2 = rL2 - editTareNewtonOffset->text().toDouble();
            double dL3 = rL3 - editTareL3->text().toDouble();

            // Calibrated Thrust (N) με Torque cross-talk (A1) + προαιρετικό LUT
            double factor = editThrustCalibrationFactor->text().toDouble();
            double A1 = editA1->text().toDouble();
            double dir = comboDirection->currentData().toDouble();

            double thrustN = 0.0;
            if (std::abs(factor) > 1e-9) {
                double grams = ((dL2 / factor) + A1 * (dL1 + dL3)) * dir;
                if (checkThrustLut->isChecked()) {
                    grams = cal.applyThrustLut(grams);
                }
                thrustN = grams * (cal.gravity / 1000.0);
            }
            lblLiveThrust->setText(QString("%1 N").arg(thrustN, 0, 'f', 3));

            // Calibrated Torque (N·m) με Thrust cross-talk (B2)
            double a = editGeomA->text().toDouble();
            double l = editGeomL->text().toDouble();
            double K = (l > a && (l + a) != 0.0) ? ((l - a) / (l + a)) : 0.0;
            double B1 = editB1->text().toDouble();
            double B2 = editB2->text().toDouble();
            double torqueDir = comboTorqueDirection->currentData().toDouble();

            double torqueNm = (B1 * (K * dL1 + dL3) + B2 * dL2) * torqueDir;
            lblLiveTorque->setText(QString("%1 N·m").arg(torqueNm, 0, 'f', 4));
        });
    liveTimer->start(100);

    // CALLBACKS & SAMPLING
    auto tareT = std::make_shared<std::array<double, 3>>(
        std::array<double, 3>{cal.tare_l1, cal.tare_thrust_offset, cal.tare_l3});
    auto tareQ = std::make_shared<std::array<double, 3>>(
        std::array<double, 3>{cal.tare_l1, cal.tare_thrust_offset, cal.tare_l3});

    auto setCalButtonsEnabled = [btnTareThrust, btnCalThrust, btnTareTorque, btnCalTorque, btnConfirm](bool enabled) {
        btnTareThrust->setEnabled(enabled);
        btnCalThrust->setEnabled(enabled);
        btnTareTorque->setEnabled(enabled);
        btnCalTorque->setEnabled(enabled);
        btnConfirm->setEnabled(enabled);
        };

    QPointer<QWidget> safeWindow(cal_window);

    auto runSampling3 = [this, safeWindow, statusLabel, setCalButtonsEnabled](
        const QString& samplingName,
        std::function<void(std::array<double, 3>)> onDone)
        {
            setCalButtonsEnabled(false);
            statusLabel->setText(QString("Sampling %1 (L1, L2, L3)... keep stand steady").arg(samplingName));

            backend_handler->startSamplingforTorque(samplingName,
                [safeWindow, onDone, setCalButtonsEnabled](std::array<double, 3> avg) {
                    if (!safeWindow) return;
                    onDone(avg);
                    setCalButtonsEnabled(true);
                },
                [safeWindow, statusLabel, setCalButtonsEnabled](const QString& errorMsg) {
                    if (!safeWindow) return;
                    statusLabel->setText("Error: " + errorMsg);
                    QMessageBox::warning(safeWindow, "Sampling Error", errorMsg);
                    setCalButtonsEnabled(true);
                });
        };

    // --- 1. TARE THRUST (0g) ---
    connect(btnTareThrust, &QPushButton::clicked, cal_window,
        [runSampling3, tareT, editTareNewtonOffset, statusLabel]() {
            runSampling3("Thrust Tare (0g)", [tareT, editTareNewtonOffset, statusLabel](std::array<double, 3> avg) {
                *tareT = avg;
                editTareNewtonOffset->setText(QString::number(avg[1], 'f', 1));
                statusLabel->setText("Thrust Tare OK. Place Thrust weight and click Calibrate Thrust.");
                });
        });

    // --- 2. CALIBRATE THRUST ---
    connect(btnCalThrust, &QPushButton::clicked, cal_window,
        [&cal, runSampling3, tareT, editThrustKnownWeight, editTareNewtonOffset,
        editThrustCalibrationFactor, editA1, editGeomA, editGeomL, editB1, editB2,
        checkManualThrust, statusLabel]() {
            double grams = editThrustKnownWeight->text().toDouble();
            if (grams <= 0.0) {
                statusLabel->setText("Error: Enter a valid Thrust weight (> 0 g).");
                return;
            }

            double t1 = (*tareT)[0];
            double t2 = editTareNewtonOffset->text().toDouble();
            double t3 = (*tareT)[2];

            runSampling3("Thrust Load",
                [&cal, grams, t1, t2, t3, editThrustCalibrationFactor, editA1,
                editGeomA, editGeomL, editB1, editB2, checkManualThrust, statusLabel](std::array<double, 3> avg) {
                    double l1 = avg[0] - t1;
                    double l2 = avg[1] - t2;
                    double l3 = avg[2] - t3;

                    if (std::abs(l2) < 10.0) {
                        statusLabel->setText(QString("Warning: Thrust raw change too small (%1).").arg(l2, 0, 'f', 1));
                        return;
                    }

                    cal.ref_T_l1 = l1;
                    cal.ref_T_l2 = l2;
                    cal.ref_T_l3 = l3;
                    cal.ref_T_grams = grams;
                    cal.has_thrust_ref = true;

                    double factor = l2 / grams; // fallback (ανεξάρτητο)
                    double A1 = 0.0;

                    if (cal.has_torque_ref) {
                        // 1. Λύση για Thrust cross-talk (A1, A2 -> factor = 1/A2)
                        double S_T = l1 + l3;
                        double S_Q = cal.ref_Q_l1 + cal.ref_Q_l3;
                        double detA = S_T * cal.ref_Q_l2 - l2 * S_Q;

                        if (std::abs(detA) > 1e-6) {
                            double A2 = (-grams * S_Q) / detA;
                            if (std::abs(A2) > 1e-12) {
                                A1 = (grams * cal.ref_Q_l2) / detA;
                                factor = 1.0 / A2;
                            }
                        }

                        // 2. Ενημέρωση και των Torque coeffs (B1, B2) αν η γεωμετρία είναι έγκυρη
                        double a = editGeomA->text().toDouble();
                        double l = editGeomL->text().toDouble();
                        if (l > a && (l + a) != 0.0) {
                            double K = (l - a) / (l + a);
                            double P_T = K * l1 + l3;
                            double P_Q = K * cal.ref_Q_l1 + cal.ref_Q_l3;
                            double detB = P_T * cal.ref_Q_l2 - l2 * P_Q;
                            if (std::abs(detB) > 1e-6) {
                                editB1->setText(QString::number((-cal.ref_Q_Nm * l2) / detB, 'f', 8));
                                editB2->setText(QString::number((cal.ref_Q_Nm * P_T) / detB, 'f', 8));
                            }
                        }

                        statusLabel->setText(QString("Full Cross-Talk Calibrated! Factor: %1, A1: %2")
                            .arg(factor, 0, 'f', 4).arg(A1, 0, 'f', 6));
                    }
                    else {
                        statusLabel->setText(QString("Thrust Calibrated! Factor: %1 (cross-talk ref saved)")
                            .arg(factor, 0, 'f', 4));
                    }

                    editThrustCalibrationFactor->setText(QString::number(factor, 'f', 6));
                    editA1->setText(QString::number(A1, 'f', 8));
                    checkManualThrust->setChecked(true);
                });
        });

    // --- 3. TARE TORQUE (0g με τον βραχίονα l πάνω) ---
    connect(btnTareTorque, &QPushButton::clicked, cal_window,
        [runSampling3, tareQ, editTareL1, editTareL3, statusLabel]() {
            runSampling3("Torque Tare (0g)", [tareQ, editTareL1, editTareL3, statusLabel](std::array<double, 3> avg) {
                *tareQ = avg;
                editTareL1->setText(QString::number(avg[0], 'f', 1));
                editTareL3->setText(QString::number(avg[2], 'f', 1));
                statusLabel->setText("Torque Tare OK. Hang weight on arm l and click Calibrate Torque.");
                });
        });

    // --- 4. CALIBRATE TORQUE ---
    connect(btnCalTorque, &QPushButton::clicked, cal_window,
        [&cal, runSampling3, tareQ, editTorqueKnownWeight, editGeomA, editGeomL,
        editTareL1, editTareL3, editB1, editB2, editThrustCalibrationFactor, editA1,
        checkManualTorque, statusLabel]() {
            double grams = editTorqueKnownWeight->text().toDouble();
            double a = editGeomA->text().toDouble();
            double l = editGeomL->text().toDouble();

            if (grams <= 0.0 || l <= a || (l + a) == 0.0) {
                statusLabel->setText("Error: Check weight (> 0 g) and geometry (l > a).");
                return;
            }

            double K = (l - a) / (l + a);
            double Q_cal = (grams / 1000.0) * cal.gravity * (l / 100.0); // N·m

            double t1 = editTareL1->text().toDouble();
            double t2 = (*tareQ)[1];
            double t3 = editTareL3->text().toDouble();

            runSampling3("Torque Load",
                [&cal, K, Q_cal, t1, t2, t3, editB1, editB2, editThrustCalibrationFactor, editA1,
                checkManualTorque, statusLabel](std::array<double, 3> avg) {
                    double l1_Q = avg[0] - t1;
                    double l2_Q = avg[1] - t2;
                    double l3_Q = avg[2] - t3;
                    double P_Q = K * l1_Q + l3_Q;

                    cal.ref_Q_l1 = l1_Q;
                    cal.ref_Q_l2 = l2_Q;
                    cal.ref_Q_l3 = l3_Q;
                    cal.ref_Q_Nm = Q_cal;
                    cal.has_torque_ref = true;

                    double B1 = 0.0, B2 = 0.0;

                    if (cal.has_thrust_ref) {
                        // 1. Λύση για Torque (B1, B2)
                        double P_T = K * cal.ref_T_l1 + cal.ref_T_l3;
                        double detB = P_T * l2_Q - cal.ref_T_l2 * P_Q;

                        if (std::abs(detB) < 1e-6) {
                            statusLabel->setText("Error: Matrix determinant too small. Check loads.");
                            return;
                        }
                        B1 = (-Q_cal * cal.ref_T_l2) / detB;
                        B2 = (Q_cal * P_T) / detB;

                        // 2. Λύση για Thrust cross-talk (A1, A2 -> factor = 1/A2)
                        double S_T = cal.ref_T_l1 + cal.ref_T_l3;
                        double S_Q = l1_Q + l3_Q;
                        double detA = S_T * l2_Q - cal.ref_T_l2 * S_Q;

                        if (std::abs(detA) > 1e-6 && cal.ref_T_grams > 0.0) {
                            double A1 = (cal.ref_T_grams * l2_Q) / detA;
                            double A2 = (-cal.ref_T_grams * S_Q) / detA;
                            if (std::abs(A2) > 1e-12) {
                                editThrustCalibrationFactor->setText(QString::number(1.0 / A2, 'f', 6));
                                editA1->setText(QString::number(A1, 'f', 8));
                            }
                        }

                        statusLabel->setText(QString("Full Cross-Talk Calibrated! K=%1, τ=%2 N·m")
                            .arg(K, 0, 'f', 2).arg(Q_cal, 0, 'f', 4));
                    }
                    else {
                        if (std::abs(P_Q) < 500.0) {
                            statusLabel->setText(QString("Warning: Torque raw change too small (%1).").arg(P_Q, 0, 'f', 1));
                            return;
                        }
                        B1 = Q_cal / P_Q;
                        B2 = 0.0;
                        statusLabel->setText(QString("Torque Calibrated (independent, B2=0)! K=%1, τ=%2 N·m")
                            .arg(K, 0, 'f', 2).arg(Q_cal, 0, 'f', 4));
                    }

                    editB1->setText(QString::number(B1, 'f', 8));
                    editB2->setText(QString::number(B2, 'f', 8));
                    checkManualTorque->setChecked(true);
                });
        });

    // --- APPLY ---
    connect(btnConfirm, &QPushButton::clicked, this, [this, &cal,
        checkManualCurrent, editLsbSelected,
        checkManualThrust, checkThrustLut, editThrustCalibrationFactor, editA1, comboDirection,
        editTareL1, editTareNewtonOffset, editTareL3,
        checkManualTorque, editGeomA, editGeomL, editB1, editB2, comboTorqueDirection,
        cal_window]() {

            double next_geom_a = editGeomA->text().toDouble();
            double next_geom_l = editGeomL->text().toDouble();
            if (next_geom_l <= next_geom_a) {
                QMessageBox::warning(cal_window, "Invalid Geometry", "Calibration arm (l) must be greater than offset (a).");
                return;
            }

            bool   next_manual_current = checkManualCurrent->isChecked();
            double next_lsb = editLsbSelected->text().toDouble();

            bool   next_manual_thrust = checkManualThrust->isChecked();
            bool   next_thrust_lut = checkThrustLut->isChecked();
            double next_thrust_factor = editThrustCalibrationFactor->text().toDouble();
            double next_A1 = editA1->text().toDouble();
            double next_direction = comboDirection->currentData().toDouble();

            double next_tare_l1 = editTareL1->text().toDouble();
            double next_tare_thrust = editTareNewtonOffset->text().toDouble();
            double next_tare_l3 = editTareL3->text().toDouble();

            bool   next_manual_torque = checkManualTorque->isChecked();
            double next_B1 = editB1->text().toDouble();
            double next_B2 = editB2->text().toDouble();
            double next_torque_direction = comboTorqueDirection->currentData().toDouble();

            bool changed = (cal.manual_current_calibration != next_manual_current ||
                cal.current_lsb_user_selected != next_lsb ||
                cal.manual_thrust_calibration != next_manual_thrust ||
                cal.enable_thrust_lut != next_thrust_lut ||
                (cal.thrust_calibration_factor != next_thrust_factor && next_thrust_factor != 0) ||
                cal.mat_A1 != next_A1 ||
                cal.direction_sign != next_direction ||
                cal.tare_l1 != next_tare_l1 ||
                cal.tare_thrust_offset != next_tare_thrust ||
                cal.tare_l3 != next_tare_l3 ||
                cal.manual_torque_calibration != next_manual_torque ||
                cal.geom_a_cm != next_geom_a ||
                cal.geom_l_cm != next_geom_l ||
                cal.mat_B1 != next_B1 ||
                cal.mat_B2 != next_B2 ||
                cal.torque_direction_sign != next_torque_direction);

            cal.manual_current_calibration = next_manual_current;
            cal.current_lsb_user_selected = next_lsb;
            cal.manual_thrust_calibration = next_manual_thrust;
            cal.enable_thrust_lut = next_thrust_lut;
            if (next_thrust_factor != 0) cal.thrust_calibration_factor = next_thrust_factor;
            cal.mat_A1 = next_A1;
            cal.direction_sign = next_direction;
            cal.tare_l1 = next_tare_l1;
            cal.tare_thrust_offset = next_tare_thrust;
            cal.tare_l3 = next_tare_l3;
            cal.manual_torque_calibration = next_manual_torque;
            cal.geom_a_cm = next_geom_a;
            cal.geom_l_cm = next_geom_l;
            cal.mat_B1 = next_B1;
            cal.mat_B2 = next_B2;
            cal.torque_direction_sign = next_torque_direction;

            if (changed) {
                this->saveSettings();
                this->updateBottomToolbar();
            }

            backend_handler->playAudio(backend_handler->audio_click_sfx_volume, "MainClick");
            cal_window->close();
        });

    cal_window->show();
}

void ThrustStandGUI::tune_controller_window() {
    if (tuning_window) {
        tuning_window->raise();
        tuning_window->activateWindow();
        return;
    }

    QWidget* win = new QWidget(nullptr, Qt::Window);
    tuning_window = win;
    win->setObjectName("ModernDialog");
    win->setWindowTitle("Controller Tuning Studio");
    win->setAttribute(Qt::WA_DeleteOnClose);
    win->setWindowIcon(QIcon(ICONPATH));
    win->setAttribute(Qt::WA_StyledBackground, true);
    win->setStyleSheet(DIALOG_STYLE);
    win->setMinimumSize(1280, 760);
    // Non-modal ώστε να δουλεύει παράλληλα με το main GUI / experiments
    win->setWindowModality(Qt::NonModal);

    auto makeSectionLabel = [win](const QString& text) {
        QLabel* l = new QLabel(text, win);
        l->setObjectName("SectionLabel");
        QFont f("Segoe UI", 9, QFont::DemiBold);
        f.setLetterSpacing(QFont::AbsoluteSpacing, 1.5);
        l->setFont(f);
        return l;
        };

    auto makeDivider = [win]() {
        QFrame* line = new QFrame(win);
        line->setFixedHeight(1);
        line->setStyleSheet("background-color: rgba(255,255,255,40); border: none;");
        return line;
        };

    QHBoxLayout* rootLayout = new QHBoxLayout(win);
    rootLayout->setContentsMargins(24, 20, 24, 20);
    rootLayout->setSpacing(22);

    // =========================================================================
    // ΑΡΙΣΤΕΡΗ ΣΤΗΛΗ: Presets + Controller + Sliders + Live Step Test
    // =========================================================================
    QWidget* leftPanel = new QWidget(win);
    leftPanel->setFixedWidth(450);
    QVBoxLayout* leftLayout = new QVBoxLayout(leftPanel);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->setSpacing(10);

    QLabel* tuneHeader = new QLabel("CONTROLLER TUNING STUDIO", win);
    tuneHeader->setObjectName("DialogHeader");
    QFont hf("Segoe UI", 14, QFont::DemiBold);
    hf.setLetterSpacing(QFont::AbsoluteSpacing, 2.5);
    tuneHeader->setFont(hf);
    tuneHeader->setAlignment(Qt::AlignCenter);
    leftLayout->addWidget(tuneHeader);

    // --- 1. GAIN PRESETS ---
    leftLayout->addWidget(makeSectionLabel("GAIN PRESETS"));

    QHBoxLayout* presetRow = new QHBoxLayout();
    QComboBox* presetCombo = new QComboBox(win);
    presetCombo->setMinimumHeight(36);
    QPushButton* btnLoadPreset = new QPushButton("Load", win);
    QPushButton* btnDelPreset = new QPushButton("Del", win);
    btnLoadPreset->setFixedSize(62, 36);
    btnDelPreset->setFixedSize(50, 36);
    btnLoadPreset->setCursor(Qt::PointingHandCursor);
    btnDelPreset->setCursor(Qt::PointingHandCursor);
    presetRow->addWidget(presetCombo, 1);
    presetRow->addWidget(btnLoadPreset);
    presetRow->addWidget(btnDelPreset);
    leftLayout->addLayout(presetRow);

    QHBoxLayout* presetSaveRow = new QHBoxLayout();
    QLineEdit* presetNameEdit = new QLineEdit(win);
    presetNameEdit->setPlaceholderText("Preset name (e.g. RPM_5in / Current_15A)...");
    presetNameEdit->setMinimumHeight(36);
    QPushButton* btnSavePreset = new QPushButton("Save", win);
    btnSavePreset->setFixedSize(80, 36);
    btnSavePreset->setCursor(Qt::PointingHandCursor);
    presetSaveRow->addWidget(presetNameEdit, 1);
    presetSaveRow->addWidget(btnSavePreset);
    leftLayout->addLayout(presetSaveRow);

    leftLayout->addSpacing(4);
    leftLayout->addWidget(makeDivider());

    // --- 2. CONTROLLER & MEASUREMENT TARGET ---
    QHBoxLayout* modeHeaders = new QHBoxLayout();
    modeHeaders->addWidget(makeSectionLabel("CONTROLLER"), 3);
    modeHeaders->addWidget(makeSectionLabel("TARGET MEASUREMENT"), 2);
    leftLayout->addLayout(modeHeaders);

    QHBoxLayout* modeRow = new QHBoxLayout();
    QComboBox* selectControllerBox = new QComboBox(win);
    selectControllerBox->setMinimumHeight(38);
    for (const QString& name : backend_handler->registered_controllers.keys()) {
        selectControllerBox->addItem(name);
    }

    QComboBox* measurementBox = new QComboBox(win);
    measurementBox->setMinimumHeight(38);
    measurementBox->addItems({ "RPM", "Current" });
    measurementBox->setCurrentText(backend_handler->tuning_target_mode);

    modeRow->addWidget(selectControllerBox, 3);
    modeRow->addWidget(measurementBox, 2);
    leftLayout->addLayout(modeRow);

    // --- 3. DYNAMIC PARAMETERS ---
    QFrame* dynamicFieldsFrame = new QFrame(win);
    QVBoxLayout* dynamicLayout = new QVBoxLayout(dynamicFieldsFrame);
    dynamicLayout->setContentsMargins(0, 6, 0, 6);
    leftLayout->addWidget(dynamicFieldsFrame);

    auto dynamic_input_fields = QSharedPointer<QMap<QString, QLineEdit*>>::create();

    QCheckBox* chkLiveApply = new QCheckBox("Live Apply while dragging sliders", win);
    chkLiveApply->setCursor(Qt::PointingHandCursor);
    chkLiveApply->setChecked(false);
    leftLayout->addWidget(chkLiveApply);

    leftLayout->addSpacing(4);
    leftLayout->addWidget(makeDivider());

    // --- 4. LIVE STEP TESTBENCH ---
    leftLayout->addWidget(makeSectionLabel("LIVE STEP RESPONSE TEST"));

    QHBoxLayout* stepRow = new QHBoxLayout();
    QLineEdit* editStepSetpoint = new QLineEdit("2000", win);
    editStepSetpoint->setMinimumHeight(36);
    auto* stepValidator = new QDoubleValidator(0.0, 100000.0, 2, editStepSetpoint);
    stepValidator->setLocale(QLocale::c());
    editStepSetpoint->setValidator(stepValidator);

    QPushButton* btnSendStep = new QPushButton("Send Step", win);
    btnSendStep->setMinimumHeight(36);
    btnSendStep->setCursor(Qt::PointingHandCursor);

    QPushButton* btnStopTest = new QPushButton("STOP", win);
    btnStopTest->setFixedSize(72, 36);
    btnStopTest->setCursor(Qt::PointingHandCursor);
    btnStopTest->setStyleSheet(
        "QPushButton { background-color: rgba(239,68,68,60); color: #fca5a5;"
        "  border: 1px solid #ef4444; border-radius: 10px; font-weight: 700; }"
        "QPushButton:hover { background-color: rgba(239,68,68,120); color: white; }");

    stepRow->addWidget(editStepSetpoint, 2);
    stepRow->addWidget(btnSendStep, 2);
    stepRow->addWidget(btnStopTest, 1);
    leftLayout->addLayout(stepRow);

    QLabel* stepHint = new QLabel("Sends a live setpoint in AUTO mode (respects Current Limit).", win);
    stepHint->setObjectName("HintLabel");
    leftLayout->addWidget(stepHint);

    leftLayout->addStretch();

    // --- APPLY BUTTON ---
    QPushButton* btnConfirm = new QPushButton("Apply & Activate Controller", win);
    btnConfirm->setObjectName("PrimaryButton");
    btnConfirm->setFixedHeight(46);
    btnConfirm->setCursor(Qt::PointingHandCursor);
    leftLayout->addWidget(btnConfirm);

    rootLayout->addWidget(leftPanel);

    // ΔΕΞΙΑ ΣΤΗΛΗ: Metrics Strip + 2 Live GraphContainers
    QWidget* rightPanel = new QWidget(win);
    QVBoxLayout* rightLayout = new QVBoxLayout(rightPanel);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(14);

    // Metrics strip
    QFrame* metricsBar = new QFrame(win);
    metricsBar->setStyleSheet(
        "QFrame { background: rgba(255,255,255,10); border: 1px solid rgba(255,255,255,30); border-radius: 12px; }"
        "QLabel { border: none; background: transparent; font-family: Consolas, monospace; font-size: 13px; font-weight: 700; }");
    QHBoxLayout* metricsLayout = new QHBoxLayout(metricsBar);
    metricsLayout->setContentsMargins(14, 8, 14, 8);

    QLabel* lblErr = new QLabel("ERR: 0.00", metricsBar);
    QLabel* lblPeak = new QLabel("PEAK: 0.00", metricsBar);
    QLabel* lblOvershoot = new QLabel("OS: 0.0%", metricsBar);
    lblErr->setStyleSheet("color: #f87171;");
    lblPeak->setStyleSheet("color: #38bdf8;");
    lblOvershoot->setStyleSheet("color: #fbbf24;");

    QPushButton* btnClearPlots = new QPushButton("Clear Plots", metricsBar);
    btnClearPlots->setFixedHeight(30);
    btnClearPlots->setCursor(Qt::PointingHandCursor);

    metricsLayout->addWidget(lblErr);
    metricsLayout->addSpacing(18);
    metricsLayout->addWidget(lblPeak);
    metricsLayout->addSpacing(18);
    metricsLayout->addWidget(lblOvershoot);
    metricsLayout->addStretch();
    metricsLayout->addWidget(btnClearPlots);
    rightLayout->addWidget(metricsBar);

    // Graph 1: Tracking (Actual vs Setpoint + Clemency Band)
    QString initialUnit = (measurementBox->currentText() == "Current") ? "A" : "rpm";
    GraphContainer* trackingGraph = new GraphContainer("Tracking: " + measurementBox->currentText(), initialUnit, win);
    trackingGraph->configureTuningPlot("Measured", "Setpoint", QColor("#fbbf24"), true);
    rightLayout->addWidget(trackingGraph, 3);

    // Graph 2: Control Effort (Throttle % vs Error)
    GraphContainer* effortGraph = new GraphContainer("Control Effort & Error", "%", win);
    effortGraph->configureTuningPlot("Throttle (%)", "Error", QColor("#f87171"), false);
    rightLayout->addWidget(effortGraph, 2);

    rootLayout->addWidget(rightPanel, 1);

    // =========================================================================
    // STATE ΓΙΑ METRICS & TIMING
    // =========================================================================
    auto elapsedTimer = QSharedPointer<QElapsedTimer>::create();
    elapsedTimer->start();
    auto stepPeak = QSharedPointer<double>::create(0.0);
    auto lastSetpoint = QSharedPointer<double>::create(0.0);

    // =========================================================================
    // HELPER LAMBDAS
    // =========================================================================
    auto refreshPresetCombo = [=](const QString& selectKey = "") {
        presetCombo->clear();
        for (const auto& p : backend_handler->controller_presets) {
            QString tag = QString("[%1 | %2] %3")
                .arg(p.measurement_type, p.controller_type.split(" ").first(), p.name);
            presetCombo->addItem(tag, p.name);
        }
        if (!selectKey.isEmpty()) {
            int idx = presetCombo->findData(selectKey);
            if (idx >= 0) presetCombo->setCurrentIndex(idx);
        }
        };

    auto applyCurrentParams = [=](bool markDirtyAndSound) {
        QString selectedName = selectControllerBox->currentText();
        Controller* ctrler = backend_handler->registered_controllers.value(selectedName, nullptr);
        if (!ctrler) return;

        QVector<QPair<QString, double>> updated_params;
        auto& c = backend_handler->ctrl_cfg;

        for (auto it = dynamic_input_fields->constBegin(); it != dynamic_input_fields->constEnd(); ++it) {
            QString key = it.key();
            double new_val = it.value()->text().replace(",", ".").toDouble();
            updated_params.push_back(qMakePair(key, new_val));

            if (key == "Throttle Increase Step")          c.throttle_step = static_cast<int>(qRound(new_val));
            else if (key == "Kp Value")                   c.Kp = new_val;
            else if (key == "Ki Value")                   c.Ki = new_val;
            else if (key == "Kd Value")                   c.Kd = new_val;
            else if (key == "b0 (System Gain)")           c.b0 = new_val;
            else if (key == "Wc (Controller Bandwidth)")  c.wc = new_val;
            else if (key == "Wo (Observer Bandwidth)")    c.wo = new_val;
        }

        ctrler->set_new_parameters(updated_params);
        backend_handler->setSelectedController(selectedName);
        selected_controller_name = selectedName;
        updateControllerIndicator();

        if (markDirtyAndSound) {
            backend_handler->unsaved_settings_changes = true;
            updateBottomToolbar();
            backend_handler->playAudio(backend_handler->audio_click_sfx_volume, "MainClick");
        }
        };

    auto populateFields = [=](const QString& controller_name, const QMap<QString, double>& overrideParams = {}) {
        QLayoutItem* item;
        while ((item = dynamicLayout->takeAt(0)) != nullptr) {
            if (item->widget()) delete item->widget();
            delete item;
        }
        dynamic_input_fields->clear();

        Controller* ctrl = backend_handler->registered_controllers.value(controller_name, nullptr);
        if (!ctrl) return;

        QFormLayout* formLayout = new QFormLayout();
        formLayout->setHorizontalSpacing(14);
        formLayout->setVerticalSpacing(14);
        formLayout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

        for (const auto& param : ctrl->return_parameter_list()) {
            QString param_name = param.first;
            double param_value = overrideParams.contains(param_name) ? overrideParams.value(param_name) : param.second;

            auto max_bound = QSharedPointer<double>::create(
                (std::abs(param_value) > 0.001) ? std::abs(param_value) * 3.0 : 1.0
            );

            QHBoxLayout* rowLayout = new QHBoxLayout();
            QSlider* slider = new QSlider(Qt::Horizontal);
            slider->setRange(0, 1000);
            slider->setValue(qBound(0, qRound((param_value / (*max_bound)) * 1000.0), 1000));

            QLineEdit* editField = new QLineEdit(QString::number(param_value, 'f', 4));
            auto* validator = new QDoubleValidator(-100000.0, 100000.0, 4, editField);
            validator->setNotation(QDoubleValidator::StandardNotation);
            validator->setLocale(QLocale::c());
            editField->setValidator(validator);
            editField->setFixedWidth(92);

            connect(slider, &QSlider::valueChanged, win, [=](int val) {
                double real_val = (val / 1000.0) * (*max_bound);
                editField->blockSignals(true);
                editField->setText(QString::number(real_val, 'f', 4));
                editField->blockSignals(false);
                if (chkLiveApply->isChecked()) applyCurrentParams(false);
                });

            connect(editField, &QLineEdit::editingFinished, win, [=]() {
                double val = editField->text().replace(",", ".").toDouble();
                if (std::abs(val) > *max_bound) *max_bound = std::abs(val) * 2.0;
                slider->blockSignals(true);
                slider->setValue(qBound(0, qRound((val / (*max_bound)) * 1000.0), 1000));
                slider->blockSignals(false);
                if (chkLiveApply->isChecked()) applyCurrentParams(false);
                });

            rowLayout->addWidget(slider, 1);
            rowLayout->addWidget(editField);
            formLayout->addRow(param_name + ":", rowLayout);
            dynamic_input_fields->insert(param_name, editField);
        }

        QWidget* formContainer = new QWidget();
        formContainer->setLayout(formLayout);
        dynamicLayout->addWidget(formContainer);
        };

    // CONNECTIONS
    connect(selectControllerBox, &QComboBox::currentTextChanged, win, [=](const QString& name) {
        populateFields(name);
        });

    connect(measurementBox, &QComboBox::currentTextChanged, win, [=](const QString& mode) {
        bool isCurrent = (mode == "Current");
        backend_handler->tuning_target_mode = mode;
        trackingGraph->setUnit(isCurrent ? "A" : "rpm");
        trackingGraph->setTitle("Tracking: " + mode);
        trackingGraph->clearData();
        effortGraph->clearData();
        editStepSetpoint->setText(isCurrent ? "5.0" : "2000");
        *stepPeak = 0.0;
        });

    // Save Preset
    connect(btnSavePreset, &QPushButton::clicked, win, [=]() {
        QString name = presetNameEdit->text().trimmed();
        if (name.isEmpty()) name = presetCombo->currentData().toString();
        if (name.isEmpty()) return;

        ControllerPreset p;
        p.name = name;
        p.controller_type = selectControllerBox->currentText();
        p.measurement_type = measurementBox->currentText();
        for (auto it = dynamic_input_fields->constBegin(); it != dynamic_input_fields->constEnd(); ++it) {
            p.params.insert(it.key(), it.value()->text().replace(",", ".").toDouble());
        }

        backend_handler->controller_presets.insert(p.name, p);
        backend_handler->active_preset_name = p.name;
        backend_handler->savePresetsToFile();
        refreshPresetCombo(p.name);
        presetNameEdit->clear();
        updateControllerIndicator();
        backend_handler->playAudio(backend_handler->audio_click_sfx_volume, "MainClick");
        });

    // Load Preset
    connect(btnLoadPreset, &QPushButton::clicked, win, [=]() {
        QString key = presetCombo->currentData().toString();
        if (!backend_handler->controller_presets.contains(key)) return;

        const ControllerPreset& p = backend_handler->controller_presets.value(key);
        selectControllerBox->blockSignals(true);
        selectControllerBox->setCurrentText(p.controller_type);
        selectControllerBox->blockSignals(false);

        measurementBox->setCurrentText(p.measurement_type);
        populateFields(p.controller_type, p.params);
        presetNameEdit->setText(p.name);
        backend_handler->active_preset_name = p.name;

        applyCurrentParams(true);
        });

    // Delete Preset
    connect(btnDelPreset, &QPushButton::clicked, win, [=]() {
        QString key = presetCombo->currentData().toString();
        if (backend_handler->controller_presets.remove(key) > 0) {
            if (backend_handler->active_preset_name == key) backend_handler->active_preset_name.clear();
            backend_handler->savePresetsToFile();
            refreshPresetCombo();
            updateControllerIndicator();
        }
        });

    // Live Step Test
    connect(btnSendStep, &QPushButton::clicked, win, [=]() {
        if (backend_handler->experiment_running) {
            QMessageBox::information(win, "Experiment Active", "Stop the running experiment before sending manual steps.");
            return;
        }
        applyCurrentParams(false);
        double sp = editStepSetpoint->text().replace(",", ".").toDouble();
        *stepPeak = 0.0;
        *lastSetpoint = sp;
        backend_handler->startLiveTuning(measurementBox->currentText(), sp);
        backend_handler->playAudio(backend_handler->audio_click_sfx_volume, "MainClick");
        });

    connect(btnStopTest, &QPushButton::clicked, win, [=]() {
        backend_handler->executeEmergencyStop();
        backend_handler->playAudio(backend_handler->audio_click_sfx_volume, "MainClick");
        });

    connect(btnClearPlots, &QPushButton::clicked, win, [=]() {
        trackingGraph->clearData();
        effortGraph->clearData();
        *stepPeak = 0.0;
        lblPeak->setText("PEAK: 0.00");
        lblOvershoot->setText("OS: 0.0%");
        });

    connect(btnConfirm, &QPushButton::clicked, win, [=]() {
        applyCurrentParams(true);
        });

    // LIVE PLOT TIMER (100 ms, ίδιο pattern με calibrate_parameters_window)
    QTimer* plotTimer = new QTimer(win);
    connect(plotTimer, &QTimer::timeout, win, [=]() {
        if (!backend_handler->process_begin) return;

        const auto& tel = backend_handler->tel;
        const auto& cfg = backend_handler->cfg;

        bool isCurrent = backend_handler->experiment_running
            ? (cfg.experiment_target_mode == "Current")
            : (measurementBox->currentText() == "Current");

        double measured = isCurrent ? tel.current : tel.rpm;
        double clemency = isCurrent ? cfg.current_clemency : static_cast<double>(cfg.rpm_clemency);

        double setpoint = 0.0;
        if (backend_handler->experiment_running && backend_handler->selected_measurement) {
            setpoint = backend_handler->selected_measurement->setpoint;
        }
        else {
            setpoint = isCurrent ? backend_handler->target_current : backend_handler->getTargetRpm();
        }

        // Αν άλλαξε το setpoint, μηδενίζουμε το peak για νέο υπολογισμό Overshoot
        if (std::abs(setpoint - *lastSetpoint) > 1e-3) {
            *lastSetpoint = setpoint;
            *stepPeak = measured;
        }
        if (measured > *stepPeak) *stepPeak = measured;

        double error = setpoint - measured;
        double overshootPct = (setpoint > 1e-3 && *stepPeak > setpoint)
            ? ((*stepPeak - setpoint) / setpoint) * 100.0
            : 0.0;

        double tSec = elapsedTimer->elapsed() / 1000.0;
        double throttlePct = backend_handler->getThrottlePercentage(tel.throttle);

        trackingGraph->addTuningDataPoint(tSec, measured, setpoint, clemency, 15.0);
        effortGraph->addTuningDataPoint(tSec, throttlePct, error, 0.0, 15.0);

        lblErr->setText(QString("ERR: %1").arg(error, 0, 'f', 2));
        lblPeak->setText(QString("PEAK: %1").arg(*stepPeak, 0, 'f', 2));
        lblOvershoot->setText(QString("OS: %1%").arg(overshootPct, 0, 'f', 1));
        });
    plotTimer->start(100);

    backend_handler->loadPresetsFromFile();
    refreshPresetCombo(backend_handler->active_preset_name);

    QString initialController = selected_controller_name;
    if (!backend_handler->registered_controllers.contains(initialController))
        initialController = selectControllerBox->itemText(0);

    selectControllerBox->blockSignals(true);
    selectControllerBox->setCurrentText(initialController);
    selectControllerBox->blockSignals(false);
    populateFields(initialController);

    win->show();
}

void ThrustStandGUI::inspect_propeller_logs_window() {
    PropellerWindow* propWindow = new PropellerWindow(backend_handler);
    propWindow->show();
}

void ThrustStandGUI::changeFunctionMode() {
    QString function_mode = backend_handler->get_function_mode();
    if (lastFunctionModeChange.isValid() && lastFunctionModeChange.elapsed() < 100) {
        return;
    }
    lastFunctionModeChange.start();

    if (current_scene != "GRAPH") {
        function_mode = (function_mode == "Basic") ? "Experiment" : "Basic";
        backend_handler->set_function_mode(function_mode);
        this->updateBottomToolbar();
        this->createMainScene();
    }
    else {
        backend_handler->playAudio(100, "ChangeToHomeFirst");
    }
}

// FUNCTIONS
void ThrustStandGUI::applyPresetByName(const QString& presetName) {
    if (!backend_handler->controller_presets.contains(presetName)) return;

    const auto& p = backend_handler->controller_presets.value(presetName);
    auto& c = backend_handler->ctrl_cfg;

    if (p.params.contains("Throttle Increase Step"))         c.throttle_step = qRound(p.params["Throttle Increase Step"]);
    if (p.params.contains("Kp Value"))                       c.Kp = p.params["Kp Value"];
    if (p.params.contains("Ki Value"))                       c.Ki = p.params["Ki Value"];
    if (p.params.contains("Kd Value"))                       c.Kd = p.params["Kd Value"];
    if (p.params.contains("b0 (System Gain)"))               c.b0 = p.params["b0 (System Gain)"];
    if (p.params.contains("Wc (Controller Bandwidth)"))      c.wc = p.params["Wc (Controller Bandwidth)"];
    if (p.params.contains("Wo (Observer Bandwidth)"))        c.wo = p.params["Wo (Observer Bandwidth)"];

    backend_handler->active_preset_name = p.name;
    backend_handler->tuning_target_mode = p.measurement_type;
    backend_handler->setSelectedController(p.controller_type);
    selected_controller_name = p.controller_type;

    updateControllers();
}

void ThrustStandGUI::updateControllers() {

    auto& ctrl = backend_handler->ctrl_cfg;
    auto& cfg = backend_handler->cfg;

    if (backend_handler->step_controller) {
        backend_handler->step_controller->set_new_parameters({
            qMakePair(QString("Throttle Increase Step"), static_cast<double>(ctrl.throttle_step)) });
           
    }
    if (backend_handler->pid_controller) {
        backend_handler->pid_controller->set_new_parameters({
            qMakePair(QString("Kp Value"), ctrl.Kp),
            qMakePair(QString("Ki Value"), ctrl.Ki),
            qMakePair(QString("Kd Value"), ctrl.Kd),
            });
    }
    if (backend_handler->adrc_controller) {
        backend_handler->adrc_controller->set_new_parameters({
            qMakePair(QString("b0 (System Gain)"), ctrl.b0),
            qMakePair(QString("Wc (Controller Bandwidth)"), ctrl.wc),
            qMakePair(QString("Wo (Observer Bandwidth)"), ctrl.wo)
            });
    }
    if (backend_handler->pid_controller) {
        backend_handler->pid_controller->setOutputLimits(cfg.min_throttle, cfg.max_throttle);
    }
    updateBottomToolbar();
    qDebug() << "Settings loaded successfully!";
}

void ThrustStandGUI::stopMotor() {
    backend_handler->executeEmergencyStop();
}

void ThrustStandGUI::escapeExperiment() {
    if (backend_handler->experiment_running) {
        backend_handler->experiment_running = false;
        this->updateBottomToolbar();
    }
}

void ThrustStandGUI::updateArmedState(bool new_arm_status) {

    backend_handler->is_armed = new_arm_status;

    if (firstIconButton) {
        this->updateBottomToolbar();
    }

    if (new_arm_status) {
        if (!backend_handler->isSoundPlaying("TelemetryConnected")) {
            backend_handler->playAudio(100, "Armed");
        }
    }
    else {
        backend_handler->playAudio(100, "Disarmed");
    }
}

double ThrustStandGUI::getThrottlePercentage(int value) {
    return backend_handler->getThrottlePercentage(value);
}

void ThrustStandGUI::serial_control_window() {
    QWidget* selection_window = new QWidget(nullptr, Qt::Window);
    selection_window->setObjectName("ModernDialog");
    selection_window->setWindowTitle("Serial Control");
    selection_window->setMinimumSize(600, 560);
    selection_window->setWindowModality(Qt::ApplicationModal);
    selection_window->setAttribute(Qt::WA_DeleteOnClose);
    selection_window->setAttribute(Qt::WA_StyledBackground, true);
    selection_window->setWindowIcon(QIcon(ICONPATH));
    selection_window->setStyleSheet(DIALOG_STYLE);

    QVBoxLayout* layout = new QVBoxLayout(selection_window);
    layout->setContentsMargins(32, 28, 32, 28);
    layout->setSpacing(12);

    // Μικρά labels με κεφαλαία και απόσταση γραμμάτων
    auto makeSectionLabel = [selection_window](const QString& text) {
        QLabel* l = new QLabel(text, selection_window);
        l->setObjectName("SectionLabel");
        QFont f("Segoe UI", 10, QFont::DemiBold);
        f.setLetterSpacing(QFont::AbsoluteSpacing, 2);
        l->setFont(f);
        return l;
        };

    // --- Επικεφαλίδα ---
    QLabel* header = new QLabel("SERIAL CONTROL", selection_window);
    header->setObjectName("DialogHeader");
    QFont hf("Segoe UI", 15, QFont::DemiBold);
    hf.setLetterSpacing(QFont::AbsoluteSpacing, 3);
    header->setFont(hf);
    header->setAlignment(Qt::AlignCenter);
    layout->addWidget(header);
    layout->addSpacing(10);

    // --- COM port ---
    layout->addWidget(makeSectionLabel("AVAILABLE COM PORTS"));

    QComboBox* dropdown1 = new QComboBox(selection_window);
    dropdown1->setMinimumHeight(40);

    QStringList ports = backend_handler->getAvailablePorts();
    dropdown1->addItems(ports);

    QString current_port = backend_handler->serial_com_port_tag;
    if (!current_port.isEmpty() && ports.contains(current_port)) {
        dropdown1->setCurrentText(current_port);
    }
    layout->addWidget(dropdown1);
    layout->addSpacing(6);

    // --- Baudrate ---
    layout->addWidget(makeSectionLabel("BAUDRATE"));

    QComboBox* dropdown2 = new QComboBox(selection_window);
    dropdown2->setMinimumHeight(40);
    dropdown2->addItems(backend_handler->baudrates);
    dropdown2->setCurrentText(QString::number(backend_handler->serial_baudrate));
    layout->addWidget(dropdown2);
    layout->addSpacing(8);

    // --- Connect ---
    QPushButton* confirmButton = new QPushButton("Connect", selection_window);
    confirmButton->setObjectName("PrimaryButton");
    confirmButton->setFixedHeight(46);
    confirmButton->setCursor(Qt::PointingHandCursor);
    layout->addWidget(confirmButton);

    // --- Διαχωριστική γραμμή ---
    layout->addSpacing(10);
    QFrame* line = new QFrame(selection_window);
    line->setFixedHeight(1);
    line->setStyleSheet("background-color: rgba(255,255,255,40); border: none;");
    layout->addWidget(line);
    layout->addSpacing(10);

    // --- Αποστολή εντολής ---
    layout->addWidget(makeSectionLabel("SEND COMMAND"));

    QLineEdit* commandInput = new QLineEdit(selection_window);
    commandInput->setMinimumHeight(40);
    commandInput->setPlaceholderText("Enter command...");
    layout->addWidget(commandInput);

    QPushButton* sendButton = new QPushButton("Send", selection_window);
    sendButton->setFixedHeight(46);
    sendButton->setCursor(Qt::PointingHandCursor);
    sendButton->setEnabled(backend_handler->isSerialConnected());
    layout->addWidget(sendButton);

    layout->addStretch();

    // --- Connect ---
    connect(confirmButton, &QPushButton::clicked, this, [this, dropdown1, dropdown2, sendButton, confirmButton]() {
        bool success = backend_handler->connectSerial(dropdown1->currentText(), dropdown2->currentText().toInt());

        if (success) {
            sendButton->setEnabled(true);
            confirmButton->setText("Connected ✓");
            confirmButton->setStyleSheet(
                "QPushButton { background-color: rgba(16,185,129,45); color: #34d399;"
                "  border: 1px solid #10b981; border-radius: 22px; font-size: 15px; font-weight: 600; }");
        }
        else {
            confirmButton->setText("Connection Failed");
            confirmButton->setStyleSheet(
                "QPushButton { background-color: rgba(239,68,68,45); color: #f87171;"
                "  border: 1px solid #ef4444; border-radius: 22px; font-size: 15px; font-weight: 600; }");
        }
        });

    // --- Send ---
    auto sendAction = [this, commandInput]() {
        QString cmd = commandInput->text();
        if (!cmd.isEmpty()) {
            backend_handler->serial_sendCommand(cmd);
            commandInput->clear();
        }
        };

    connect(sendButton, &QPushButton::clicked, this, sendAction);
    connect(commandInput, &QLineEdit::returnPressed, this, sendAction);

    selection_window->show();
}

// SETTINGS FUNCTIONS

void ThrustStandGUI::setupSettingsFields() {
    
    auto& cfg = backend_handler->cfg;
    auto& cal = backend_handler->cal;
    auto& mqttcfg = backend_handler->mqttcfg;
    auto& ctrl = backend_handler->ctrl_cfg;

    settings_fields = QVector<SettingsElements>{
        // --- Data & MQTT ---
        { { "Data Source:", "", "", false, &backend_handler->selected_data_source, SettingsElements::String },
        { "MQTT Broker IP:", "", "e.g. 192.168.1.10", false, &mqttcfg.mqtt_broker, SettingsElements::String },
        { "MQTT Port:", "", "1883", true, &mqttcfg.mqtt_port, SettingsElements::Int },
        { "Receive Topic (Subscription):", "", "", false, &mqttcfg.mqtt_receive_topic, SettingsElements::String },
        { "Send Topic (Publishing):", "", "", false, &mqttcfg.mqtt_send_topic, SettingsElements::String },

        // --- Configuration ---
        { "Propeller Name:", "", "", false, &cfg.propeller_name, SettingsElements::String },
        { "Angle Of Attack (deg):", "", "Enter AOA", true, &cfg.angle_of_attack, SettingsElements::Double },
        { "Airspeed (m/sec):", "", "Enter airspeed", true, &cfg.airspeed, SettingsElements::Double },
        { "Min Throttle (us):", "", "", true, &cfg.min_throttle, SettingsElements::Int },
        { "Max Throttle (us):", "", "", true, &cfg.max_throttle, SettingsElements::Int },
        { "Max RPM:", "", "", true, &cfg.max_rpm, SettingsElements::Int },
        { "RPM Clemency:", "", "", true, &cfg.rpm_clemency, SettingsElements::Int },
        { "RPM Step:", "", "", true, &cfg.rpm_step, SettingsElements::Int },
        { "Thrust Stabilizing WaitTime (ms):", "", "", true, &cfg.thrust_stab_wait_time_ms, SettingsElements::Int },
        { "Wait After Thrust (ms):", "", "", true, &cfg.record_data_wait_time_ms, SettingsElements::Int },
        { "Current Limit (A):", "", "", true, &cfg.current_limit, SettingsElements::Double },

        // --- CALIBRATION (NEW FIELDS FOR SAVING)---
        { "Current Offset (A):", "", "", true, &cal.current_offset, SettingsElements::Double },

        // Manual Bools
        { "Manual Current Calibration:", "", "", false, &cal.manual_current_calibration, SettingsElements::Bool },
        { "Manual Thrust Calibration:", "", "", false, &cal.manual_thrust_calibration, SettingsElements::Bool },
        { "Manual Torque Calibration:", "", "", false, &cal.manual_torque_calibration, SettingsElements::Bool },
        { "Enable Thrust LUT:", "", "", false, &cal.enable_thrust_lut, SettingsElements::Bool },
        { "Torque Direction Sign:", "", "", true, &cal.torque_direction_sign, SettingsElements::Double },
        // Tare & Factors
        { "Thrust Cal Factor:", "", "", true, &cal.thrust_calibration_factor, SettingsElements::Double },
        { "Thrust Coeff A1:", "", "", true, &cal.mat_A1, SettingsElements::Double },
        { "Thrust Tare (RAW):", "", "", true, &cal.tare_thrust_offset, SettingsElements::Double },
        { "Direction Sign:", "", "", true, &cal.direction_sign, SettingsElements::Double },
        { "Torque Tare L1 (RAW):", "", "", true, &cal.tare_l1, SettingsElements::Double },
        { "Torque Tare L3 (RAW):", "", "", true, &cal.tare_l3, SettingsElements::Double },
        { "Torque Geom Offset a (cm):", "", "", true, &cal.geom_a_cm, SettingsElements::Double },
        { "Torque Geom Arm l (cm):", "", "", true, &cal.geom_l_cm, SettingsElements::Double },
        { "Torque Coeff B1:", "", "", true, &cal.mat_B1, SettingsElements::Double },
        { "Torque Coeff B2:", "", "", true, &cal.mat_B2, SettingsElements::Double },
        { "Current LSB Selected:", "", "", true, &cal.current_lsb_user_selected, SettingsElements::Double },

        // --- Toggles / Booleans ---
        { "Sound:", "", "", false, &(backend_handler->soundOn), SettingsElements::Bool },
        { "Log Only On Experiment:", "", "", false, &(cfg.log_only_during_experiment), SettingsElements::Bool },
        { "RPM Filter:", "", "", false, &(backend_handler->use_rpm_filter), SettingsElements::Bool },

        // --- STEP CONTROLLER ---
        { "Throttle Increase Step:", "", "Throttle Step", true, &ctrl.throttle_step, SettingsElements::Int },
        // --- PID CONTROLLER ---
        { "Kp:", "", "Proportional Gain", true, &ctrl.Kp, SettingsElements::Double },
        { "Ki:", "", "Integral Gain", true, &ctrl.Ki, SettingsElements::Double },
        { "Kd:", "", "Derivative Gain", true, &ctrl.Kd, SettingsElements::Double },

        // --- ADRC CONTROLLER ---
        { "ADRC: b0 (Gain):", "", "System Gain", true, &ctrl.b0, SettingsElements::Double },
        { "ADRC: Wc (Bandwidth):", "", "Controller Bandwidth", true, &ctrl.wc, SettingsElements::Double },
        { "ADRC: Wo (Observer):", "", "Observer Bandwidth", true, &ctrl.wo, SettingsElements::Double },
        { "Selected Controller:", "", "", false, &selected_controller_name, SettingsElements::String }
   } };
}

void ThrustStandGUI::chooseSettings() {

    for (auto& field : settings_fields) {
        field.entry = nullptr;
        field.label = nullptr;
    }

    QWidget* settings_window = new QWidget(nullptr, Qt::Window);
    settings_window->setObjectName("ModernDialog");
    settings_window->setWindowTitle("Settings");
    settings_window->setFixedSize(620, 780);
    settings_window->setWindowModality(Qt::ApplicationModal);
    settings_window->setAttribute(Qt::WA_DeleteOnClose);
    settings_window->setAttribute(Qt::WA_StyledBackground, true);
    settings_window->setWindowIcon(QIcon(ICONPATH));
    settings_window->setStyleSheet(DIALOG_STYLE);

    QVBoxLayout* main_layout = new QVBoxLayout(settings_window);
    main_layout->setContentsMargins(28, 24, 28, 24);
    main_layout->setSpacing(16);

    QLabel* header = new QLabel("SETTINGS", settings_window);
    header->setObjectName("DialogHeader");
    QFont hf("Segoe UI", 15, QFont::DemiBold);
    hf.setLetterSpacing(QFont::AbsoluteSpacing, 3);
    header->setFont(hf);
    header->setAlignment(Qt::AlignCenter);
    main_layout->addWidget(header);

    QTabWidget* tabWidget = new QTabWidget(settings_window);
    tabWidget->setDocumentMode(false);

    QWidget* generalTab = new QWidget(), * mqttTab = new QWidget(), * limitTab = new QWidget(),
        * audioTab = new QWidget(), * expTab = new QWidget(), * controllerTab = new QWidget();

    QVBoxLayout* generalLayout = new QVBoxLayout(generalTab), * mqttLayout = new QVBoxLayout(mqttTab),
        * limitLayout = new QVBoxLayout(limitTab), * audioLayout = new QVBoxLayout(audioTab),
        * expLayout = new QVBoxLayout(expTab), * controllerLayout = new QVBoxLayout(controllerTab);

    for (auto l : { generalLayout, mqttLayout, limitLayout, audioLayout, expLayout, controllerLayout }) {
        l->setContentsMargins(22, 20, 22, 20);
        l->setSpacing(6);
    }

    QGridLayout* ctrlGrid = new QGridLayout();
    ctrlGrid->setHorizontalSpacing(16);
    ctrlGrid->setVerticalSpacing(12);
    controllerLayout->addLayout(ctrlGrid);
    int ctrlCellCount = 0;

    for (auto& field : settings_fields) {
        if (field.labeltext == "Manual Current Calibration:" ||
            field.labeltext == "Manual Thrust Calibration:" ||
            field.labeltext == "Manual Torque Calibration:" ||
            field.labeltext == "Thrust Cal Factor:" ||
            field.labeltext == "Thrust Coeff A1:" ||
            field.labeltext == "Thrust Tare (RAW):" ||
            field.labeltext == "Direction Sign:" ||
            field.labeltext == "Current LSB Selected:" ||
            field.labeltext == "Torque Tare L1 (RAW):" ||
            field.labeltext == "Torque Tare L3 (RAW):" ||
            field.labeltext == "Torque Geom Offset a (cm):" ||
            field.labeltext == "Torque Geom Arm l (cm):" ||
            field.labeltext == "Torque Coeff B1:" ||
            field.labeltext == "Torque Coeff B2:" ||
            field.labeltext == "Enable Thrust LUT:" ||
            field.labeltext == "Torque Direction Sign:")
        {
            continue;
        }

        QString shownText = field.labeltext;
        if (shownText.endsWith(":")) shownText.chop(1);
        field.label = new QLabel(shownText.toUpper(), settings_window);
        field.label->setObjectName("SectionLabel");
        QFont lf("Segoe UI", 9, QFont::DemiBold);
        lf.setLetterSpacing(QFont::AbsoluteSpacing, 1.5);
        field.label->setFont(lf);

        bool isControllerField = field.labeltext.startsWith("PID") ||
            field.labeltext == "Active Controller:" ||
            field.labeltext.startsWith("ADRC") ||
            field.labeltext.startsWith("Step") ||
            field.labeltext.startsWith("Throttle Increase") ||
            field.labeltext.startsWith("Kp") ||
            field.labeltext.startsWith("Ki") ||
            field.labeltext.startsWith("Kd") ||
            field.labeltext.startsWith("Clamping") ||
            field.labeltext.startsWith("Integral");

        if (field.type == SettingsElements::Bool) {
            QCheckBox* checkBox = new QCheckBox("Enabled", settings_window);
            checkBox->setChecked(*static_cast<bool*>(field.targetVar));
            checkBox->setCursor(Qt::PointingHandCursor);
            checkBox->setMinimumHeight(34);
            field.entry = checkBox;
        }
        else if (field.labeltext == "Data Source:") {
            QComboBox* comboBox = new QComboBox(settings_window);
            comboBox->addItems({ "MQTT", "SERIAL" });
            comboBox->setCurrentText(*static_cast<QString*>(field.targetVar));
            comboBox->setMinimumHeight(40);
            field.entry = comboBox;
        }
        else if (field.labeltext == "Active Controller:") {
            QComboBox* comboBox = new QComboBox(settings_window);
            comboBox->addItems(backend_handler->registered_controllers.keys());
            comboBox->setCurrentText(*static_cast<QString*>(field.targetVar));
            comboBox->setMinimumHeight(40);
            field.entry = comboBox;
        }
        else {
            QLineEdit* lineEdit = new QLineEdit(settings_window);
            lineEdit->setMinimumHeight(40);
            if (!field.placeholder.isEmpty()) lineEdit->setPlaceholderText(field.placeholder);

            if (field.type == SettingsElements::String) {
                lineEdit->setText(*static_cast<QString*>(field.targetVar));
            }
            else if (field.type == SettingsElements::Int) {
                lineEdit->setText(QString::number(*static_cast<int*>(field.targetVar)));
                lineEdit->setValidator(new QIntValidator(0, 100000, lineEdit));
            }
            else if (field.type == SettingsElements::Double) {
                int decimals = isControllerField ? 4 : 2;
                lineEdit->setText(QString::number(*static_cast<double*>(field.targetVar), 'f', decimals));
                lineEdit->setValidator(new QDoubleValidator(lineEdit));
            }
            field.entry = lineEdit;
        }

        if (isControllerField) {
            QWidget* cell = new QWidget(settings_window);
            QVBoxLayout* cl = new QVBoxLayout(cell);
            cl->setContentsMargins(0, 0, 0, 0);
            cl->setSpacing(4);
            cl->addWidget(field.label);
            cl->addWidget(field.entry);
            ctrlGrid->addWidget(cell, ctrlCellCount / 2, ctrlCellCount % 2);
            ctrlCellCount++;
            continue;
        }

        QVBoxLayout* target = generalLayout;
        if (field.labeltext == "Sound:") {
            target = audioLayout;
        }
        else if (field.labeltext.contains("Topic") || field.labeltext.contains("MQTT")) {
            target = mqttLayout;
        }
        else if (field.labeltext.contains("Max") || field.labeltext.contains("Min") || field.labeltext.contains("Limit")) {
            target = limitLayout;
        }
        else if ((field.labeltext.contains("RPM") && field.labeltext != "RPM Filter:") ||
            field.labeltext.contains("Step") ||
            field.labeltext.contains("WaitTime") ||
            field.labeltext.contains("After")) {
            target = expLayout;
        }

        target->addWidget(field.label);
        target->addWidget(field.entry);
        target->addSpacing(10);
    }

    for (auto l : { generalLayout, mqttLayout, limitLayout, audioLayout, expLayout, controllerLayout }) l->addStretch();

    tabWidget->addTab(generalTab, "General");
    tabWidget->addTab(expTab, "Experiment");
    tabWidget->addTab(controllerTab, "Controllers");
    tabWidget->addTab(limitTab, "Limits");
    tabWidget->addTab(mqttTab, "MQTT");
    tabWidget->addTab(audioTab, "Audio");

    QPushButton* confirmButton = new QPushButton("Confirm Settings", settings_window);
    confirmButton->setObjectName("PrimaryButton");
    confirmButton->setFixedHeight(48);
    confirmButton->setCursor(Qt::PointingHandCursor);

    main_layout->addWidget(tabWidget, 1);
    main_layout->addWidget(confirmButton);

    connect(confirmButton, &QPushButton::clicked, this, [this, settings_window]() mutable {

        QString new_rx, new_tx, new_broker;
        for (const auto& f : settings_fields) {
            if (!f.entry) continue;

            if (f.labeltext == "MQTT Broker IP:") new_broker = qobject_cast<QLineEdit*>(f.entry)->text().trimmed();
            if (f.labeltext == "Receive Topic (Subscription):") new_rx = qobject_cast<QLineEdit*>(f.entry)->text().trimmed();
            if (f.labeltext == "Send Topic (Publishing):") new_tx = qobject_cast<QLineEdit*>(f.entry)->text().trimmed();
        }

        if (new_broker.isEmpty() || new_rx.isEmpty() || new_tx.isEmpty()) {
            QMessageBox::warning(settings_window, "Error", "MQTT Broker IP and Topics cannot be empty.");
            return;
        }

        double old_current_offset = backend_handler->cal.current_offset;
        QString old_broker = backend_handler->mqttcfg.mqtt_broker;
        QString old_rx_topic = backend_handler->mqttcfg.mqtt_receive_topic;
        QString old_tx_topic = backend_handler->mqttcfg.mqtt_send_topic;
        const QString old_controller_name = selected_controller_name;

        bool changed = false;

        for (const auto& field : settings_fields) {
            if (!field.entry) continue;

            if (field.type == SettingsElements::Bool) {
                QCheckBox* cb = qobject_cast<QCheckBox*>(field.entry);
                if (cb) {
                    bool newVal = cb->isChecked();
                    bool* target = static_cast<bool*>(field.targetVar);
                    if (*target != newVal) { *target = newVal; changed = true; }
                }
            }
            else if (field.labeltext == "Data Source:" || field.labeltext == "Active Controller:") {
                QComboBox* cb = qobject_cast<QComboBox*>(field.entry);
                if (cb) {
                    QString newVal = cb->currentText();
                    QString* target = static_cast<QString*>(field.targetVar);
                    if (*target != newVal) { *target = newVal; changed = true; }
                }
            }
            else {
                QLineEdit* le = qobject_cast<QLineEdit*>(field.entry);
                if (le) {
                    QString textVal = le->text().trimmed();

                    if (field.type == SettingsElements::String) {
                        QString* target = static_cast<QString*>(field.targetVar);
                        if (*target != textVal) { *target = textVal; changed = true; }
                    }
                    else if (field.type == SettingsElements::Int) {
                        int newVal = textVal.toInt();
                        int* target = static_cast<int*>(field.targetVar);
                        if (*target != newVal) { *target = newVal; changed = true; }
                    }
                    else if (field.type == SettingsElements::Double) {
                        double newVal = textVal.replace(",", ".").toDouble();
                        double* target = static_cast<double*>(field.targetVar);
                        if (*target != newVal) { *target = newVal; changed = true; }
                    }
                }
            }
        }

        if (changed) {
            backend_handler->unsaved_settings_changes = true;
            this->updateBottomToolbar();
        }

        if (selected_controller_name != old_controller_name &&
            backend_handler->registered_controllers.contains(selected_controller_name)) {
            backend_handler->setSelectedController(selected_controller_name);
        }
        updateControllerIndicator();

        auto& ctrl = backend_handler->ctrl_cfg;

        if (backend_handler->step_controller) {
            backend_handler->step_controller->set_new_parameters({
                qMakePair(QString("Throttle Increase Step"),  static_cast<double>(backend_handler->ctrl_cfg.throttle_step)) });      
        }
        if (backend_handler->pid_controller) {
            backend_handler->pid_controller->set_new_parameters({
                qMakePair(QString("Kp Value"), ctrl.Kp),
                qMakePair(QString("Ki Value"), ctrl.Ki),
                qMakePair(QString("Kd Value"), ctrl.Kd)
                });
        }
        if (backend_handler->adrc_controller) {
            backend_handler->adrc_controller->set_new_parameters({
                qMakePair(QString("b0 (System Gain)"), ctrl.b0),
                qMakePair(QString("Wc (Controller Bandwidth)"), ctrl.wc),
                qMakePair(QString("Wo (Observer Bandwidth)"), ctrl.wo)
                });
        }

        auto& tel = backend_handler->tel;
        auto& cal = backend_handler->cal;

        if (cal.current_offset != old_current_offset) {
            tel.current = (tel.current - old_current_offset) + cal.current_offset;
            if (!backend_handler->process_begin && instantcurrentGUI) {
                instantcurrentGUI->updateData(tel.current);
            }
        }

        backend_handler->setSoundStatus(backend_handler->soundOn);
        backend_handler->playAudio(backend_handler->audio_click_sfx_volume, "MainClick");

        if (old_broker != backend_handler->mqttcfg.mqtt_broker ||
            old_rx_topic != backend_handler->mqttcfg.mqtt_receive_topic ||
            old_tx_topic != backend_handler->mqttcfg.mqtt_send_topic) {
            backend_handler->change_mqtt_topic();
        }

        settings_window->close();
        });

    settings_window->show();
}

void ThrustStandGUI::saveSettings() {

    int label_width = 30;
    auto& save_file = backend_handler->save_file;
    auto& save_file_path = backend_handler->save_file_path;
    if (save_file == nullptr) {
        save_file = new QFile(save_file_path, this);

        if (!save_file->open(QIODevice::Append | QIODevice::Text)) {
            delete save_file;
            save_file = nullptr;
            return;
        }
        QTextStream out(save_file);
        out << "\nLast Save Settings Session: "
            << QDateTime::currentDateTime().toString("dd/MM/yyyy HH:mm:ss")
            << "\n";
    }

    QTextStream out(save_file);
    QString timestamp = QDateTime::currentDateTime().toString("HH:mm:ss");

    for (const auto& field : settings_fields) {
        if (field.targetVar == nullptr) continue; // Ασφάλεια: αν ξεχάσεις κάποιον pointer

        QString valueStr;

        if (field.type == SettingsElements::Bool) {
            bool val = *(static_cast<bool*>(field.targetVar));
            valueStr = val ? "Yes" : "No";
        }
        else if (field.type == SettingsElements::Int) {
            int val = *(static_cast<int*>(field.targetVar));
            valueStr = QString::number(val);
        }
        else if (field.type == SettingsElements::Double) {
            double val = *(static_cast<double*>(field.targetVar));
            valueStr = QString::number(val, 'g', 12);
        }
        else if (field.type == SettingsElements::String) {
            QString* target = static_cast<QString*>(field.targetVar);
            valueStr = *target;
        }

        QString cleanLabel = field.labeltext;
        cleanLabel.remove(":");
        cleanLabel = cleanLabel.trimmed();

        out << QString("%1 : %2\n").arg(cleanLabel, -label_width).arg(valueStr);
    }
    out << "------------------------------------------------\n";
    backend_handler->unsaved_settings_changes = false;
    this->updateBottomToolbar();
    save_file->flush();
}

void ThrustStandGUI::loadSettings() {

    auto& save_file = backend_handler->save_file;
    auto& save_file_path = backend_handler->save_file_path;

    QFile file(save_file_path);

    if (!file.exists()) {
        qDebug() << "No settings file found. Using defaults.";
        return;
    }

    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        qWarning() << "Could not open settings file for reading.";
        return;
    }

    QTextStream in(&file);
    while (!in.atEnd()) {
        QString line = in.readLine();

        if (line.startsWith("-") || line.trimmed().isEmpty()) continue;

        int colonIndex = line.indexOf(":");
        if (colonIndex == -1) continue;


        QString key = line.left(colonIndex).trimmed();
        QString value = line.mid(colonIndex + 1).trimmed();

        for (const auto& field : settings_fields) {

            // Αφαιρούμε το ':' και τα κενά από το labeltext για να ταιριάζει με το key του txt
            QString expectedKey = field.labeltext;
            expectedKey.remove(":");
            expectedKey = expectedKey.trimmed();

            if (expectedKey == key && field.targetVar != nullptr) {

                if (field.type == SettingsElements::Bool) {
                    *(static_cast<bool*>(field.targetVar)) = (value.toLower() == "yes" || value.toLower() == "true");
                }
                else if (field.type == SettingsElements::Int) {
                    *(static_cast<int*>(field.targetVar)) = value.toInt();
                }
                else if (field.type == SettingsElements::Double) {
                    *(static_cast<double*>(field.targetVar)) = value.toDouble();
                }
                else if (field.type == SettingsElements::String) {
                    *(static_cast<QString*>(field.targetVar)) = value;
                }

                break;
            }
        }
    }

    file.close();

    backend_handler->change_mqtt_topic();

    this->updateControllers();
    this->updateBottomToolbar();
    backend_handler->audio_handler->setSoundStatus(backend_handler->soundOn);

    qDebug() << "Settings loaded successfully!";
}

// EXPERIMENT FUNCTIONS

void ThrustStandGUI::setupExperimentFields() {

    auto& cfg = backend_handler->cfg;
    auto& cal = backend_handler->cal;
    auto& mqttcfg = backend_handler->mqttcfg;

    experiment_fields = QVector<SettingsElements>{
        // --- General Settings ---
        { "Propeller Name:", "", "", false, &cfg.propeller_name, SettingsElements::String },
        { "Thrust Threshold:", "", "", true, &cfg.stabilize_target_threshold, SettingsElements::Double },

        // --- Aerodynamics / Environment ---
        { "Angle Of Attack (deg):", "", "", true, &cfg.angle_of_attack, SettingsElements::Double },
        { "Airspeed (m/sec):", "", "Enter airspeed in m/sec", true, &cfg.airspeed, SettingsElements::Double },

        // --- Thrust & RPM Parameters ---
        { "Target Mode:", "", "", false, &cfg.experiment_target_mode, SettingsElements::String },
        { "Initial Step Setpoints:", "", "0 = disabled", true, &cfg.initial_step_setpoints, SettingsElements::Int },
        { "Thrust Clemency:", "", "", true, &cfg.thrust_clemency, SettingsElements::Double },
        { "RPM Step:", "", "", true, &cfg.rpm_step, SettingsElements::Int },
        { "Max RPM:", "", "", true, &cfg.max_rpm, SettingsElements::Int },
        { "RPM Clemency:", "", "", true, &cfg.rpm_clemency, SettingsElements::Int },
        { "Use MaxRPM Logic:", "", "", false, &cfg.use_max_rpm_logic, SettingsElements::Bool },

        // --- Current Parameters ---
        { "Current Step (A):", "", "", true, &cfg.current_step, SettingsElements::Double },
        { "Max Current (A):", "", "", true, &cfg.max_current, SettingsElements::Double },
        { "Current Clemency (A):", "", "", true, &cfg.current_clemency, SettingsElements::Double },
        { "Use Max Current Logic", "", "", false, &cfg.use_max_current_logic, SettingsElements::Bool },
        // --- Timings & Delays ---
        { "Thrust Stabilizing WaitTime (ms):", "", "", true, &cfg.thrust_stab_wait_time_ms, SettingsElements::Int },
        { "Transition Delay Time (ms):", "", "", true, &cfg.transition_delay_ms, SettingsElements::Int },
        { "Wait After Thrust (ms):", "", "", true, &cfg.record_data_wait_time_ms, SettingsElements::Int },

        // --- Experiment Bounds ---
        { "Experiment is Static", "", "", false, &cfg.experiment_is_static, SettingsElements::Bool },
        { "First Experiment", "", "", false, &cfg.first_experiment, SettingsElements::Bool }
    };

}

void ThrustStandGUI::customizeExperiment() {

    auto& cfg = backend_handler->cfg;
    auto& cal = backend_handler->cal;
    auto& tel = backend_handler->tel;

    QWidget* settings_window = new QWidget(nullptr, Qt::Window);
    settings_window->setObjectName("ModernDialog");
    settings_window->setWindowTitle("Experiment Settings");
    settings_window->setMinimumSize(900, 620);
    settings_window->setWindowModality(Qt::ApplicationModal);
    settings_window->setAttribute(Qt::WA_DeleteOnClose);
    settings_window->setAttribute(Qt::WA_StyledBackground, true);
    settings_window->setWindowIcon(QIcon(ICONPATH));
    settings_window->setStyleSheet(DIALOG_STYLE);

    QVBoxLayout* layout = new QVBoxLayout(settings_window);
    layout->setContentsMargins(32, 24, 32, 24);
    layout->setSpacing(10);

    QLabel* header = new QLabel("EXPERIMENT SETTINGS", settings_window);
    header->setObjectName("DialogHeader");
    QFont hf("Segoe UI", 15, QFont::DemiBold);
    hf.setLetterSpacing(QFont::AbsoluteSpacing, 3);
    header->setFont(hf);
    header->setAlignment(Qt::AlignCenter);
    layout->addWidget(header);
    layout->addSpacing(6);

    auto makeSectionHeader = [&](const QString& title) {
        QLabel* t = new QLabel(title, settings_window);
        t->setObjectName("SectionLabel");
        QFont f("Segoe UI", 11, QFont::DemiBold);
        f.setLetterSpacing(QFont::AbsoluteSpacing, 3);
        t->setFont(f);
        layout->addWidget(t);

        QFrame* line = new QFrame(settings_window);
        line->setFixedHeight(1);
        line->setStyleSheet("background-color: rgba(255,255,255,40); border: none;");
        layout->addWidget(line);
        return t;
        };

    auto createSectionGrid = [&](const QString& title, int cols) {
        makeSectionHeader(title);
        QGridLayout* grid = new QGridLayout();
        grid->setHorizontalSpacing(18);
        grid->setVerticalSpacing(10);
        for (int c = 0; c < cols; ++c) grid->setColumnStretch(c, 1);
        layout->addLayout(grid);
        layout->addSpacing(8);
        return grid;
        };

    // 1. GENERAL (3 στήλες)
    QGridLayout* generalGrid = createSectionGrid("GENERAL", 3);

    // 2. CONTROL & THRUST (4 στήλες)
    QGridLayout* controlGrid = createSectionGrid("CONTROL & THRUST", 4);

    // 3. ΔΥΝΑΜΙΚΗ ΕΝΟΤΗΤΑ (RPM ή CURRENT)
    QLabel* targetSectionLabel = makeSectionHeader("RPM PARAMETERS");

    QWidget* rpmPage = new QWidget(settings_window);
    QVBoxLayout* rpmPageLayout = new QVBoxLayout(rpmPage);
    rpmPageLayout->setContentsMargins(0, 0, 0, 0);
    rpmPageLayout->setSpacing(8);
    QGridLayout* rpmGrid = new QGridLayout();
    rpmGrid->setHorizontalSpacing(18);
    rpmGrid->setVerticalSpacing(10);
    for (int c = 0; c < 3; ++c) rpmGrid->setColumnStretch(c, 1);
    rpmPageLayout->addLayout(rpmGrid);

    QWidget* currentPage = new QWidget(settings_window);
    QVBoxLayout* currentPageLayout = new QVBoxLayout(currentPage);
    currentPageLayout->setContentsMargins(0, 0, 0, 0);
    currentPageLayout->setSpacing(8);
    QGridLayout* currentGrid = new QGridLayout();
    currentGrid->setHorizontalSpacing(18);
    currentGrid->setVerticalSpacing(10);
    for (int c = 0; c < 3; ++c) currentGrid->setColumnStretch(c, 1);
    currentPageLayout->addLayout(currentGrid);

    layout->addWidget(rpmPage);
    layout->addWidget(currentPage);
    layout->addSpacing(8);

    // 4. TIMINGS (3 στήλες)
    QGridLayout* timingGrid = createSectionGrid("TIMINGS", 3);

    QHash<QGridLayout*, int> gridCols;
    gridCols[generalGrid] = 3;
    gridCols[controlGrid] = 4;
    gridCols[rpmGrid] = 3;
    gridCols[currentGrid] = 3;
    gridCols[timingGrid] = 3;

    QHash<QGridLayout*, int> cellCount;
    auto addCell = [&](QGridLayout* grid, QWidget* label, QWidget* entry) {
        QWidget* cell = new QWidget(settings_window);
        QVBoxLayout* cl = new QVBoxLayout(cell);
        cl->setContentsMargins(0, 0, 0, 0);
        cl->setSpacing(4);
        cl->addWidget(label);
        cl->addWidget(entry);
        int n = cellCount[grid]++;
        int cols = gridCols.value(grid, 3);
        grid->addWidget(cell, n / cols, n % cols);
        };

    QHBoxLayout* boundsRow = new QHBoxLayout();
    boundsRow->setSpacing(30);
    boundsRow->addStretch();

    QComboBox* targetModeBox = nullptr;

    for (auto& field : experiment_fields) {

        if (field.type == SettingsElements::Bool) {
            QString checkText = field.labeltext;
            if (checkText.endsWith(":")) checkText.chop(1);

            QCheckBox* checkBox = new QCheckBox(checkText, settings_window);
            checkBox->setChecked(*static_cast<bool*>(field.targetVar));
            checkBox->setCursor(Qt::PointingHandCursor);
            checkBox->setMinimumHeight(32);

            field.entry = checkBox;
            field.label = nullptr;

            if (field.labeltext.contains("RPM")) {
                rpmPageLayout->addWidget(checkBox);
            }
            else if (field.labeltext.contains("Current")) {
                currentPageLayout->addWidget(checkBox);
            }
            else {
                boundsRow->addWidget(checkBox);
            }
            continue;
        }

        QString shownText = field.labeltext;
        if (shownText.endsWith(":")) shownText.chop(1);
        field.label = new QLabel(shownText.toUpper(), settings_window);
        field.label->setObjectName("SectionLabel");
        QFont lf("Segoe UI", 9, QFont::DemiBold);
        lf.setLetterSpacing(QFont::AbsoluteSpacing, 1.5);
        field.label->setFont(lf);

        if (field.labeltext == "Propeller Name:") {
            QComboBox* propellerBox = new QComboBox(settings_window);
            propellerBox->setEditable(true);
            propellerBox->setMinimumHeight(40);
            propellerBox->lineEdit()->setPlaceholderText("Add new propeller...");
            for (const auto& prop : cfg.propeller_list) propellerBox->addItem(prop);

            int idx = propellerBox->findText(cfg.propeller_name);
            if (idx != -1) propellerBox->setCurrentIndex(idx);
            else propellerBox->setCurrentText(cfg.propeller_name);
            field.entry = propellerBox;
        }
        else if (field.labeltext == "Angle Of Attack (deg):") {
            QComboBox* aoaBox = new QComboBox(settings_window);
            aoaBox->setMinimumHeight(40);
            for (const auto& val : cfg.aoa_list) aoaBox->addItem(val);

            int idx = aoaBox->findText(QString::number(cfg.angle_of_attack));
            if (idx != -1) aoaBox->setCurrentIndex(idx);
            field.entry = aoaBox;
        }
        else if (field.labeltext == "Target Mode:") {
            targetModeBox = new QComboBox(settings_window);
            targetModeBox->setMinimumHeight(40);
            targetModeBox->addItems({ "RPM", "Current" });
            targetModeBox->setCurrentText(cfg.experiment_target_mode);
            field.entry = targetModeBox;
        }
        else {
            QLineEdit* lineEdit = new QLineEdit(field.initialValue, settings_window);
            lineEdit->setMinimumHeight(40);
            if (!field.placeholder.isEmpty()) lineEdit->setPlaceholderText(field.placeholder);

            if (field.type == SettingsElements::String) {
                lineEdit->setText(*static_cast<QString*>(field.targetVar));
            }
            else if (field.type == SettingsElements::Int) {
                lineEdit->setText(QString::number(*static_cast<int*>(field.targetVar)));
                lineEdit->setValidator(new QIntValidator(0, 100000, lineEdit));
            }
            else if (field.type == SettingsElements::Double) {
                lineEdit->setText(QString::number(*static_cast<double*>(field.targetVar), 'f', 2));
                auto* v = new QDoubleValidator(lineEdit);
                v->setLocale(QLocale::c());
                lineEdit->setValidator(v);
            }

            field.entry = lineEdit;
        }

        // Κατανομή στην αντίστοιχη ενότητα
        QGridLayout* target = controlGrid;
        if (field.labeltext == "Propeller Name:" ||
            field.labeltext == "Angle Of Attack (deg):" ||
            field.labeltext == "Airspeed (m/sec):") {
            target = generalGrid;
        }
        else if (field.labeltext.contains("RPM")) {
            target = rpmGrid;
        }
        else if (field.labeltext.contains("Current")) {
            target = currentGrid;
        }
        else if (field.labeltext.contains("WaitTime") ||
            field.labeltext.contains("Delay") ||
            field.labeltext.contains("Wait After")) {
            target = timingGrid;
        }

        addCell(target, field.label, field.entry);
    }

    // Εναλλαγή RPM / Current UI σε πραγματικό χρόνο
    auto updateModeVisibility = [targetSectionLabel, rpmPage, currentPage](const QString& mode) {
        bool isCurrent = (mode == "Current");
        targetSectionLabel->setText(isCurrent ? "CURRENT MODE PARAMETERS" : "RPM MODE PARAMETERS");
        rpmPage->setVisible(!isCurrent);
        currentPage->setVisible(isCurrent);
        };

    updateModeVisibility(cfg.experiment_target_mode);
    if (targetModeBox) {
        connect(targetModeBox, &QComboBox::currentTextChanged, settings_window, updateModeVisibility);
    }

    boundsRow->addStretch();
    layout->addLayout(boundsRow);
    layout->addStretch();

    QPushButton* confirmButton = new QPushButton("Confirm Settings", settings_window);
    confirmButton->setObjectName("PrimaryButton");
    confirmButton->setFixedHeight(48);
    confirmButton->setCursor(Qt::PointingHandCursor);
    layout->addWidget(confirmButton);

    connect(confirmButton, &QPushButton::clicked, this, [this, &cfg, &cal, &tel, settings_window]() mutable {

        auto findEntryByLabel = [&](const QString& label) -> QWidget* {
            for (const auto& field : experiment_fields) {
                if (field.labeltext == label) return field.entry;
            }
            return nullptr;
            };
        auto getEntryText = [&](const QString& label) -> QString {
            QLineEdit* entry = qobject_cast<QLineEdit*>(findEntryByLabel(label));
            return entry ? entry->text().trimmed() : "";
            };

        for (auto& field : experiment_fields) {
            if (field.type == SettingsElements::Bool) {
                QCheckBox* new_value_box = qobject_cast<QCheckBox*>(field.entry);
                *static_cast<bool*>(field.targetVar) = new_value_box ? new_value_box->isChecked() : false;
                continue;
            }
            else if (field.type == SettingsElements::Int) {
                *static_cast<int*>(field.targetVar) = getEntryText(field.labeltext).toInt();
                continue;
            }
            else if (field.type == SettingsElements::Double) {
                if (auto* cb = qobject_cast<QComboBox*>(field.entry))
                    *static_cast<double*>(field.targetVar) = cb->currentText().replace(",", ".").toDouble();
                else
                    *static_cast<double*>(field.targetVar) = getEntryText(field.labeltext).replace(",", ".").toDouble();
                continue;
            }
            else if (field.type == SettingsElements::String) {
                QComboBox* propBox = qobject_cast<QComboBox*>(findEntryByLabel(field.labeltext));
                if (propBox) {
                    *static_cast<QString*>(field.targetVar) = propBox->currentText();
                }
                continue;
            }
        }

        if (!cfg.propeller_name.isEmpty() &&
            !cfg.propeller_list.contains(cfg.propeller_name)) {
            cfg.propeller_list.append(cfg.propeller_name);
        }

        backend_handler->playAudio(backend_handler->audio_click_sfx_volume, "MainClick");
        qDebug() << "New Experiment Begins";
        backend_handler->experiment_running = true;

        this->updateBottomToolbar();
        backend_handler->syncMeasurementsFromConfig();
        this->start_experiment();

        settings_window->close();
        });

    settings_window->show();
}

void ThrustStandGUI::start_experiment() {

    backend_handler->resetExperiment();

    if (!backend_handler->auto_mode_timer) { // an den exei ginei allocate gia to timer kanto -- efoson den exei ginei den exoyme kanei experiment

        backend_handler->auto_mode_timer = new QTimer(this);
        connect(backend_handler->auto_mode_timer, &QTimer::timeout, this, [this]() { // connecting timer with experiment execution 
            if (this->backend_handler) this->backend_handler->execute_experiment(); });  

        connect(backend_handler, &BackendHandler::requestWindTunnelTransition, this, &ThrustStandGUI::create_approve_window);
    }

    if (!backend_handler->auto_mode_timer->isActive()) {
        backend_handler->auto_mode_timer->start(auto_mode_timer_interval_ms);
    }

}

void ThrustStandGUI::onExperimentFinished() {
    backend_handler->experiment_running = false;
    this->updateBottomToolbar();
    if (backend_handler->get_function_mode() == "Experiment") customizeExperiment();
}

void ThrustStandGUI::create_updater_window(const QString& newVersion, const QString& downloadUrl, UpdateManager* updater) {
    if (updater_window) {
        updater_window->raise();
        return;
    }

    updater_window = new QWidget(nullptr, Qt::Window);
    updater_window->setObjectName("ModernDialog");
    updater_window->setWindowTitle("Software Update");
    updater_window->setMinimumSize(420, 240);
    updater_window->setWindowModality(Qt::ApplicationModal);
    updater_window->setAttribute(Qt::WA_DeleteOnClose);
    updater_window->setAttribute(Qt::WA_StyledBackground, true);
    updater_window->setWindowIcon(QIcon(ICONPATH));
    updater_window->setStyleSheet(DIALOG_STYLE);

    QVBoxLayout* layout = new QVBoxLayout(updater_window);
    layout->setContentsMargins(32, 28, 32, 28);
    layout->setSpacing(12);

    // Τίτλος
    QLabel* header = new QLabel("UPDATE AVAILABLE", updater_window);
    header->setObjectName("DialogHeader");
    QFont hf("Segoe UI", 15, QFont::DemiBold);
    hf.setLetterSpacing(QFont::AbsoluteSpacing, 3);
    header->setFont(hf);
    header->setAlignment(Qt::AlignCenter);
    layout->addWidget(header);

    // Υπότιτλος με την έκδοση
    QLabel* infoLabel = new QLabel(
        QString("Version v%1 is available.\nDownload and restart ThrustStandGUI now?").arg(newVersion),
        updater_window
    );
    infoLabel->setAlignment(Qt::AlignCenter);
    layout->addWidget(infoLabel);
    layout->addSpacing(8);

    // Μπάρα προόδου (κρυφή μέχρι να πατηθεί το Update)
    QProgressBar* progressBar = new QProgressBar(updater_window);
    progressBar->setRange(0, 100);
    progressBar->setValue(0);
    progressBar->setVisible(false);
    layout->addWidget(progressBar);

    // Κουμπιά Update & Later
    QHBoxLayout* btnLayout = new QHBoxLayout();
    btnLayout->setSpacing(12);

    QPushButton* laterButton = new QPushButton("Later", updater_window);
    laterButton->setFixedHeight(46);
    laterButton->setCursor(Qt::PointingHandCursor);

    QPushButton* updateButton = new QPushButton("Update Now", updater_window);
    updateButton->setObjectName("PrimaryButton");
    updateButton->setFixedHeight(46);
    updateButton->setCursor(Qt::PointingHandCursor);

    btnLayout->addWidget(laterButton);
    btnLayout->addWidget(updateButton);
    layout->addLayout(btnLayout);

    // Κουμπί Later -> κλείνει το παράθυρο
    connect(laterButton, &QPushButton::clicked, this, [this]() {
        backend_handler->playAudio(backend_handler->audio_click_sfx_volume, "MainClick");
        if (updater_window) updater_window->close();
        });

    // Κουμπί Update Now -> ξεκινάει το κατέβασμα
    connect(updateButton, &QPushButton::clicked, this, [this, updater, downloadUrl, updateButton, laterButton, infoLabel, progressBar]() {
        backend_handler->playAudio(backend_handler->audio_click_sfx_volume, "MainClick");

        updateButton->setEnabled(false);
        laterButton->setEnabled(false);
        infoLabel->setText("Downloading update... Please wait.");
        progressBar->setVisible(true);

        connect(updater, &UpdateManager::downloadProgress, progressBar, [progressBar](qint64 rec, qint64 total) {
            if (total > 0) {
                progressBar->setValue(static_cast<int>((rec * 100) / total));
            }
            });

        updater->downloadAndInstall(downloadUrl);
        });

    updater_window->show();
}

void ThrustStandGUI::create_approve_window() {

    if (approve_window) {
        approve_window->raise();
        return;
    }

    approve_window = new QWidget(nullptr, Qt::Window);
    approve_window->setWindowFlag(Qt::WindowCloseButtonHint, false);
    approve_window->setObjectName("ModernDialog");
    approve_window->setWindowTitle("Approve Transition");
    approve_window->setMinimumSize(300, 200);
    approve_window->setWindowModality(Qt::ApplicationModal);
    approve_window->setAttribute(Qt::WA_DeleteOnClose);
    approve_window->setAttribute(Qt::WA_StyledBackground, true);
    approve_window->setWindowIcon(QIcon(ICONPATH));
    approve_window->setStyleSheet(DIALOG_STYLE);

    QVBoxLayout* layout = new QVBoxLayout(approve_window);
    layout->setContentsMargins(32, 28, 32, 28);
    layout->setSpacing(12);

    QLabel* header = new QLabel("APPROVE TRANSITION WHEN WINDTUNNEL IS STABLE", approve_window);
    header->setObjectName("DialogHeader");
    QFont hf("Segoe UI", 15, QFont::DemiBold);
    hf.setLetterSpacing(QFont::AbsoluteSpacing, 3);
    header->setFont(hf);
    header->setAlignment(Qt::AlignCenter);
    layout->addWidget(header);
    layout->addSpacing(10);

    QPushButton* confirmButton = new QPushButton("Approve Transition", approve_window);
    confirmButton->setObjectName("PrimaryButton");
    confirmButton->setFixedHeight(46);
    confirmButton->setCursor(Qt::PointingHandCursor);
    layout->addWidget(confirmButton);

    connect(confirmButton, &QPushButton::clicked, this, [this]() {
        backend_handler->cfg.manual_transition_approved = true;
        backend_handler->playAudio(backend_handler->audio_click_sfx_volume, "MainClick");
        if (approve_window) approve_window->close();
        });

    approve_window->show();
}
