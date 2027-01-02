#include "BackendHandler.h"
#include "Mqttclient.h"
#include <QFileDialog>
#include <QMessageBox>
#include <QDesktopServices>
#include <QCoreApplication>
#include <algorithm>
#include <QtSerialPort/QSerialPortInfo>

using namespace std;

QString default_mode = "MANUAL";

BackendHandler::BackendHandler(QObject* parent, QObject* defaultValue) :
    QObject(parent),
    mode(default_mode)
{
    serial_port = new QSerialPort(this);
    mqtt_data_timer = new QTimer(this);
    basic_auto_timer = new QTimer(this);

    initLogFile();

    connect(this, &BackendHandler::mqttSendTopicChanged, this, &BackendHandler::updateMqttSendTopic);
    connect(this, &BackendHandler::publishMqtt, this, &BackendHandler::publishMqttMessage);
    connect(mqtt_data_timer, &QTimer::timeout, this, &BackendHandler::updateMqttData);
    connect(basic_auto_timer, &QTimer::timeout, this, &BackendHandler::handleAutoMode); // with this handleMode works
        
    mqtt_data_timer->start(MQTT_DELAY);
    start_mqtt();

    basic_auto_timer->setInterval(100);

    audio_handler = new AudioHandler(this);

    step_controller = new StepController(0, 0, ctrl_cfg.throttle_step);
    pid_controller = new PidController(ctrl_cfg.Kp, ctrl_cfg.Ki, ctrl_cfg.Kd, ctrl_cfg.initial_i_term, cfg.min_throttle, cfg.max_throttle);
    adrc_controller = new ADRCController(ctrl_cfg.b0, ctrl_cfg.wc, ctrl_cfg.wo, cfg.min_throttle, cfg.max_throttle);
    registerController("Step Controller", step_controller);
    registerController("PID Controller", pid_controller);
    registerController("ADRC Controller", adrc_controller);

    selected_controller = step_controller; // by default otan den exw save ksekinaw me ton step controller

    syncMeasurementsFromConfig(); // me ayto arxikopoiw ta Measurement Values

    selected_measurement = &rpm_measurement;
}

BackendHandler::~BackendHandler() {
    delete step_controller;
    delete pid_controller;
    delete adrc_controller;
}

void BackendHandler::set_function_mode(QString new_function_mode) {
    this->function_mode = new_function_mode;
    if (new_function_mode != "Basic") {
        if (basic_auto_timer) basic_auto_timer->stop();
        if (mode != "MANUAL") {
            mode = "MANUAL";
            emit modeChanged(mode);
        }
    }
}

QString BackendHandler::get_function_mode() {
    return this->function_mode;
}

void BackendHandler::syncMeasurementsFromConfig() {
    rpm_measurement = {
    &tel.rpm,                                // value
    static_cast<double>(cfg.rpm_step),       // setpoint_step
    0.0,                                     // setpoint
    static_cast<double>(cfg.max_rpm),        // max_value
    static_cast<double>(cfg.rpm_clemency),   // interval_clemency
    0.0,                                     // lower_interval_bound
    0.0,                                   // upper_interval_bound
    cfg.use_max_rpm_logic,                   // use_max_value_logic
    false                                    // target_value_reached
    };

    current_measurement = {
        &tel.current,                            // value
        cfg.current_step,                                     // setpoint_step (15A ζητησανε τα αεροδυναμικα)
        0.0,                                     // setpoint
        cfg.max_current,                                    // max_value
        cfg.current_clemency,                                     // interval_clemency (±0.2 A)
        0.0,                                     // lower_interval_bound
        0.0,                                   // upper_interval_bound
        cfg.use_max_current_logic,                                    // use_max_value_logic -> το θελω true για το current για να τερματισω στα 30Α
        false                                    // target_value_reached
    };

    selected_measurement = (cfg.experiment_target_mode == "Current")
        ? &current_measurement
        : &rpm_measurement;
}

// TELEMETRY FUNCTIONS

void BackendHandler::receiveTelemetry(const QString& data, QString source) {

    if (source != selected_data_source) return;

    QString cleanData = data.trimmed().replace(" ", "");
    QMap<QString, double> value_keeper;
    QStringList parts = cleanData.split(",");

    for (const QString& part : parts) {
        QStringList pair = part.split(":");
        if (pair.size() == 2) {
            bool ok;
            double val = pair[1].toDouble(&ok);
            if (ok) {
                value_keeper[pair[0]] = val;
            }
        }
    }

    if (!value_keeper.isEmpty()) {
        updateTelemetry(value_keeper);
    }

    bool previous_write_status = write_logs;

    if (cfg.windtunnel_transitioning) write_logs = false;
    else if (cfg.log_only_during_experiment) write_logs = experiment_running;
    else write_logs = true;

    if (tel.voltage == battery_removed_voltage_value) tel.voltage = 0;

    if (tel.voltage == 0) {
        if (is_armed) emit armedStateChanged(false); // disarm
    }
    else {
        if (!is_armed) emit armedStateChanged(true); // an den einai armed kanto gia tash!=0
    }

    if (write_logs != previous_write_status) {
        emit loggingStateChanged(write_logs);
    }

    logToFile(true);
}

void BackendHandler::updateTelemetry(QMap<QString, double> value_keeper) {

    cal.last_raw_l1 = value_keeper.value("Torque1", cal.last_raw_l1);
    cal.last_raw_thrust = value_keeper.value("Thrust", cal.last_raw_thrust);
    cal.last_raw_l3 = value_keeper.value("Torque2", cal.last_raw_l3);

    tel.thrust = calibrate_thrust(cal.last_raw_thrust);
    tel.torque = calibrate_torque(cal.last_raw_l1, cal.last_raw_l3);
    tel.rpm = value_keeper.value("RPM", tel.rpm);
    tel.current = calibrate_current(value_keeper.value("Current", tel.current)) + cal.current_offset;
    tel.voltage = value_keeper.value("Voltage", tel.voltage);
    tel.throttle = value_keeper.value("Throttle", tel.throttle);
    tel.power = tel.voltage * tel.current;

    if (use_rpm_filter) {
        tel.rpm = RPMFilter(tel.rpm);
    }
    else {
        RPMFilter(tel.rpm);
    }

    emit telemetryUpdated();
}

// CALIBRATION FUNCTIONS

double BackendHandler::RPMFilter(double new_rpm) {
    rpm_buffer.push_back(new_rpm);

    if (rpm_buffer.size() > rpm_filter_window) {
        rpm_buffer.erase(rpm_buffer.begin());
    }

    QVector<double> sorted_buffer = rpm_buffer;
    std::sort(sorted_buffer.begin(), sorted_buffer.end());

    return sorted_buffer[sorted_buffer.size() / 2];
}

double BackendHandler::calibrate_current(double esp_current) {
    if (!cal.manual_current_calibration) return esp_current;
    double rawC_avg = esp_current / cal.current_lsb_user_esp;
    double new_current = rawC_avg * cal.current_lsb_user_selected;
    return new_current;
}

double BackendHandler::calibrate_thrust(double raw_thrust) {
	cal.last_raw_thrust = raw_thrust; // saving last raw value

    if (!cal.manual_thrust_calibration || cal.thrust_calibration_factor == 0) {
        return raw_thrust;
    }

    double l1 = cal.last_raw_l1 - cal.tare_l1;
    double l2 = raw_thrust - cal.tare_thrust_offset;
    double l3 = cal.last_raw_l3 - cal.tare_l3;

    double grams = (l2 / cal.thrust_calibration_factor) + cal.mat_A1 * (l1 + l3);

    if (cal.enable_thrust_lut) {
        grams = cal.applyThrustLut(grams);
    }

    double newton = (grams / 1000.0) * cal.gravity;

    return newton * cal.direction_sign;
}

double BackendHandler::calibrate_torque(double raw_l1, double raw_l3) {
    cal.last_raw_l1 = raw_l1; // saving last raw value l1
    cal.last_raw_l3 = raw_l3; // saving last raw value l3

    if (!cal.manual_torque_calibration || (cal.mat_B1 == 0.0 && cal.mat_B2 == 0.0)) {
        return raw_l3;
    }

    double l1 = raw_l1 - cal.tare_l1;
    double l2 = cal.last_raw_thrust - cal.tare_thrust_offset; // Παίρνει το τρέχον raw thrust
    double l3 = raw_l3 - cal.tare_l3;

    double K = (cal.geom_l_cm - cal.geom_a_cm) / (cal.geom_l_cm + cal.geom_a_cm);

    return cal.torque_direction_sign * (cal.mat_B1 * (K * l1 + l3) + cal.mat_B2 * l2);
}

void BackendHandler::startSamplingforTorque(const QString& samplingName, std::function<void(std::array<double, 3>)> onComplete, std::function<void(const QString&)> onError, int totalSamples, int intervalMs)
   
{
    if (is_sampling) {
        if (onError) onError("A sampling operation is already in progress.");
        return;
    }

    if (totalSamples <= 0) {
        if (onError) onError("Invalid sample count.");
        return;
    }

    is_sampling = true;
    QTimer* timer = new QTimer();
    auto count = std::make_shared<int>(0);
    auto sum = std::make_shared<std::array<double, 3>>(std::array<double, 3>{0.0, 0.0, 0.0});

    QObject::connect(timer, &QTimer::timeout,
        [this, timer, count, sum, totalSamples, samplingName, onComplete, onError]() {
            double v1 = cal.last_raw_l1;
            double v2 = cal.last_raw_thrust; // L2 (Thrust)
            double v3 = cal.last_raw_l3;

            if (std::isnan(v1) || std::isnan(v2) || std::isnan(v3) ||
                std::isinf(v1) || std::isinf(v2) || std::isinf(v3)) {
                timer->stop();
                timer->deleteLater();
                is_sampling = false;
                if (onError) onError(QString("%1 failed: invalid sensor reading.").arg(samplingName));
                return;
            }

            (*sum)[0] += v1;
            (*sum)[1] += v2;
            (*sum)[2] += v3;
            (*count)++;

            if (*count >= totalSamples) {
                timer->stop();
                timer->deleteLater();
                is_sampling = false;

                std::array<double, 3> avg = {
                    (*sum)[0] / static_cast<double>(totalSamples),
                    (*sum)[1] / static_cast<double>(totalSamples),
                    (*sum)[2] / static_cast<double>(totalSamples)
                };
                if (onComplete) onComplete(avg);
            }
        });

    QTimer::singleShot(150, [timer, intervalMs]() {
        timer->start(intervalMs);
        });
}

// LOGGING FUNCTIONS

QString BackendHandler::getCurrentLogFilePath() const {
    QString dirPath = log_directory;
    if (dirPath.isEmpty() || !QFileInfo(dirPath).isAbsolute()) {
        dirPath = QCoreApplication::applicationDirPath() + QDir::separator() +
            (dirPath.isEmpty() ? "Logs" : dirPath);
    }

    QDir dir(dirPath);
    if (!dir.exists()) {
        dir.mkpath(".");
    }

    // Καθαρισμός ονόματος προπέλας από χαρακτήρες που απαγορεύονται σε filenames
    QString propName = cfg.propeller_name.trimmed();
    if (propName.isEmpty()) {
        propName = "Unknown_Propeller";
    }
    propName.replace(QRegularExpression(R"([\\/:*?"<>|])"), "_");

    return dir.filePath(propName + ".csv");
}

void BackendHandler::logToFile(bool status) {
    if (!status || !write_logs) return;

    QString currentPath = getCurrentLogFilePath();
    QFile file(currentPath);
    bool write_header = (!file.exists() || file.size() == 0);

    if (!file.open(QIODevice::Append | QIODevice::Text)) {
        qWarning() << "Error opening log file:" << currentPath << file.errorString();
        return;
    }

    QString timestamp = QDateTime::currentDateTime().toString("HH:mm:ss");
    double throttle_pct = getThrottlePercentage(tel.throttle);

    QVector<QPair<QString, QString>> log_columns = {
        { "Timestamp",        timestamp },
        { "Thrust (N)",       QString::number(tel.thrust, 'f', 2) },
        { "Torque (N*m)",     QString::number(tel.torque, 'f', 3) },
        { "Voltage (V)",      QString::number(tel.voltage, 'f', 2) },
        { "Current (A)",      QString::number(tel.current, 'f', 2) },
        { "RPM",              QString::number(tel.rpm, 'f', 0) },
        { "Throttle (%)",     QString::number(throttle_pct, 'f', 2) },
        { "Power (W)",        QString::number(tel.power, 'f', 2) },
        { "Propeller Name",   cfg.propeller_name },
        { "AOA (deg)",        QString::number(cfg.angle_of_attack, 'f', 2) },
        { "Airspeed (m/sec)", QString::number(cfg.airspeed, 'f', 2) }
    };

    QStringList headers;
    QStringList values;

    // Διαχωρισμός των headers και των values
    for (const auto& col : log_columns) {
        headers << col.first;
        values << col.second;
    }

    QTextStream out(&file);

    if (write_header) {
        out << headers.join(";") << "\n";
    }
    out << values.join(";") << "\n";

    file.close();
}

void BackendHandler::initLogFile() {
    // Εξασφαλίζει ότι υπάρχει ο φάκελος Logs χωρίς να φτιάχνει άδεια CSV πριν ξεκινήσει το logging
    QString dirPath = QFileInfo(getCurrentLogFilePath()).absolutePath();
    log_directory = dirPath;
    qDebug() << "Log directory initialized:" << log_directory;
}

void BackendHandler::chooseLogLocation() {
    // Ο χρήστης διαλέγει ΦΑΚΕΛΟ (όχι όνομα αρχείου, αφού το όνομα βγαίνει από την προπέλα)
    QString initialDir = QFileInfo(getCurrentLogFilePath()).absolutePath();
    QString newDir = QFileDialog::getExistingDirectory(
        nullptr,
        "Select Logs Folder",
        initialDir,
        QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks
    );

    if (!newDir.isEmpty()) {
        log_directory = newDir;
        qDebug() << "New log directory set to:" << log_directory;
    }
}

void BackendHandler::openLogFile() {
    QString fullFilePath = getCurrentLogFilePath();

    if (!QFile::exists(fullFilePath)) {
        QMessageBox::information(nullptr, "No Log Yet",
            QString("Δεν υπάρχει ακόμα log για την προπέλα:\n%1").arg(cfg.propeller_name));
        return;
    }

    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(fullFilePath))) {
        QMessageBox::critical(nullptr, "Error", "Could not open file with the system default application.");
    }
}

// SERIAL FUNCTIONS

void BackendHandler::handleSerial(bool status) {
    if (status) {
        if (serial_port->isOpen()) {
            serial_port->close();
            qDebug() << "Closed previous serial port.";
        }

        serial_port->setPortName(serial_com_port_tag);
        serial_port->setBaudRate(serial_baudrate);

        if (serial_port->open(QIODevice::ReadWrite)) {
            connect(serial_port, &QSerialPort::readyRead, this, &BackendHandler::readSerialData, Qt::UniqueConnection);
            qDebug() << "Opened serial port" << serial_com_port_tag << "at" << serial_baudrate;
        }
        else {
            qWarning() << "Cannot open port" << serial_com_port_tag << ":" << serial_port->errorString();
        }
    }
    else {
        if (serial_port->isOpen()) {
            serial_port->close();
            qDebug() << "Serial port closed.";
        }
    }
}

QStringList BackendHandler::getAvailablePorts() {
    QStringList ports;
    for (const QSerialPortInfo& info : QSerialPortInfo::availablePorts()) {
        ports << info.portName();
    }
    return ports;
}

bool BackendHandler::connectSerial(const QString& portName, int baudrate) {
    serial_com_port_tag = portName;
    serial_baudrate = baudrate;

    playAudio(audio_click_sfx_volume, "MainClick");
    confirmPort(); // Η υπάρχουσα συνάρτησή σου για σύνδεση

    return isSerialConnected();
}

void BackendHandler::confirmPort() {
    qDebug() << "Selected COM port:" << serial_com_port_tag;
    qDebug() << "Selected baudrate:" << serial_baudrate;
    handleSerial(running);
}

bool BackendHandler::isSerialConnected() const {
    return (serial_port && serial_port->isOpen());
}

void BackendHandler::readSerialData() {
    while (serial_port->canReadLine()) {
        QByteArray data = serial_port->readLine();
        if (!data.isEmpty()) {
            QString serialData = QString::fromUtf8(data).trimmed();
            qDebug() << "Full Line Received:" << serialData;

            if (!process_begin) {
                process_begin = true;
                playAudio(100, "TelemetryConnected"); // Προαιρετικά, για να ακούσεις ότι συνδέθηκε
            }

            receiveTelemetry(serialData, "SERIAL");
        }
    }
}

void BackendHandler::serial_sendCommand(QString command) {
    if (!serial_port || !serial_port->isOpen()) {
        qDebug() << "Serial not open!";
        return;
    }

    if (!command.endsWith("\n"))
        command += "\n";

    QByteArray data = command.toUtf8();
    qint64 bytes = serial_port->write(data);
    serial_port->flush();

    qDebug() << "TX:" << data << "bytes:" << bytes;
}

// MQTT FUNCTIONS

void BackendHandler::start_mqtt() {
    if (mqttcfg.mqtt_client) {
        mqttcfg.mqtt_client->disconnectFromBroker();
        delete mqttcfg.mqtt_client; // διαγραφη παλιου reference
        mqttcfg.mqtt_client = nullptr;
    }
    mqttcfg.mqtt_client = new MqttClient(mqttcfg.mqtt_broker, mqttcfg.mqtt_port, mqttcfg.mqtt_receive_topic, mqttcfg.mqtt_send_topic, this);

    connect(mqttcfg.mqtt_client, &MqttClient::onConnected, this, &BackendHandler::onMqttConnected);
    connect(mqttcfg.mqtt_client, &MqttClient::onDisconnected, this, &BackendHandler::onMqttDisconnected);
    connect(mqttcfg.mqtt_client, &MqttClient::on_mqtt_message, this, &BackendHandler::onMqttMessageReceived);

    mqttcfg.mqtt_client->connectToBroker();
}

void BackendHandler::publishMqttMessage(const QString& topic, const QString& payload) {
    if (mqttcfg.mqtt_client) {
        qint32 id = mqttcfg.mqtt_client->publish(topic, payload);
        if (id != -1) {
            qDebug() << "MQTT PUBLISHED via Wrapper: Topic=" << topic << ", Payload=" << payload << ", ID=" << id;
        }
        else {
            qWarning() << "ERROR publishing via Wrapper. Client state is likely disconnected.";
        }
    }
    else {
        qWarning() << "MQTT Client Wrapper not initialized. Message not sent.";
    }
}

void BackendHandler::disconnect_mqtt() {
    auto& mqtt_client = mqttcfg.mqtt_client;

    if (mqtt_client == nullptr) {
        qDebug() << "MQTT client was never initialized.";
        return;
    }

    if (mqtt_client->getState() == QMqttClient::Connected) {
        mqtt_client->unsubscribe(QMqttTopicFilter(mqttcfg.mqtt_receive_topic));
        mqtt_client->unsubscribe(QMqttTopicFilter(mqttcfg.mqtt_send_topic));
        mqtt_client->disconnectFromHost();
        qDebug() << "Unsubscribed and requested disconnection from MQTT Broker.";
    }
}

void BackendHandler::change_mqtt_topic() {
    disconnect_mqtt();
    updateMqttSendTopic(mqttcfg.mqtt_send_topic);
    start_mqtt();
}

void BackendHandler::onMqttConnected() {
    qDebug() << "Connected to MQTT Broker:" << mqttcfg.mqtt_broker << ":" << mqttcfg.mqtt_port;
}

void BackendHandler::onMqttDisconnected() {
    qDebug() << "Disconnected from MQTT Broker.";
}

void BackendHandler::onMqttMessageReceived(const QString& data) {
    if (!process_begin) {
        process_begin = true;
        playAudio(100, "TelemetryConnected");
    }

    mqttcfg.last_mqtt_data = data.toUtf8();
    qDebug() << "received (MQTT String Data):" << data;
}

void BackendHandler::updateMqttSendTopic(const QString& newTopic) {
    mqttcfg.mqtt_send_topic = newTopic;
    qDebug() << "ModeHandler MQTT Topic updated to:" << newTopic;
}

void BackendHandler::updateMqttData() {
    if (!mqttcfg.last_mqtt_data.isEmpty()) {
        receiveTelemetry(QString::fromUtf8(mqttcfg.last_mqtt_data), "MQTT");
        mqttcfg.last_mqtt_data.clear();
    }
}

// AUDIO FUNCTIONS

void BackendHandler::playAudio(int volume, QString audio_tag) {
    if (audio_handler) audio_handler->playSound(volume, audio_tag);
}

bool BackendHandler::isSoundPlaying(QString audio) {
    return audio_handler ? audio_handler->isSoundPlaying(audio) : false;
}

void BackendHandler::setSoundStatus(bool sound_status) {
    if (audio_handler) audio_handler->setSoundStatus(sound_status);
}

// BASIC MODE FUNCTIONS 

void BackendHandler::manualToggleBasicMode(int state) {
    if (state == Qt::Checked) {
        mode = "AUTO";
        qDebug() << "Mode changed to AUTO";
        if (selected_controller) selected_controller->reset();

        if (function_mode == "Basic" && !experiment_running) {
            basic_auto_timer->start();
        }
    }
    else if (state == Qt::Unchecked) {
        mode = "MANUAL";
        qDebug() << "Mode changed to MANUAL";
        basic_auto_timer->stop();
    }

    emit modeChanged(mode);
}

void BackendHandler::handleAutoMode() {
    

    double dt_sec = (basic_auto_timer && basic_auto_timer->interval() > 0
        ? basic_auto_timer->interval() : 100) / 1000.0;

    bool isCurrent = (tuning_target_mode == "Current");
    double setpoint = isCurrent ? target_current : target_rpm;
    double measured = isCurrent ? tel.current : tel.rpm;
    double clemency = isCurrent ? cfg.current_clemency : static_cast<double>(cfg.rpm_clemency);

    if (selected_controller) {
        selected_controller->set_new_bounds(setpoint - clemency, setpoint + clemency);
        int new_throttle = selected_controller->update(setpoint, measured, tel.throttle, dt_sec);
        if (new_throttle >= cfg.min_throttle && new_throttle <= cfg.max_throttle) {
            sendThrottle(new_throttle);
        }
    }
}

void BackendHandler::applySliderControlValue(int value) {
    qDebug() << "Slider moved! Mode:" << mode << "Value:" << value << "Topic:" << mqttcfg.mqtt_send_topic;
    if (mode == "MANUAL") {
        slider_stored_value = static_cast<double>(value);
        sendThrottle(value);
    }
    else if (mode == "AUTO") {
        target_rpm = static_cast<double>(value);
    }
}

double BackendHandler::getThrottlePercentage(int current_throttle) {

    if (cfg.max_throttle <= cfg.min_throttle)
        return 0.0;

    return 100.0 * (current_throttle - cfg.min_throttle) / (cfg.max_throttle - cfg.min_throttle);
}

// AUTO-CONTROLLER FUNCTIONS

void BackendHandler::registerController(const QString& name, Controller* controller) {
    if (controller == nullptr) return;
    registered_controllers.insert(name, controller);
}

void BackendHandler::setSelectedController(const QString& name) {

    auto controller_iterator = registered_controllers.constFind(name);
    if (controller_iterator == registered_controllers.cend()) {
        return;
    }
    selected_controller = controller_iterator.value();

    if (selected_controller) selected_controller->reset();
}

// EXPERIMENT FUNCTIONS

void BackendHandler::initialize_stabilizing_thrust() {
    stabilizing_thrust = true;
    thrustSampleBuffer.clear();

    int dt_ms = auto_mode_timer ? auto_mode_timer->interval() : 100;
    if (dt_ms <= 0) dt_ms = 100;
    max_thrust_samples = std::max(1, cfg.thrust_stab_wait_time_ms / dt_ms);
}

void BackendHandler::executeEmergencyStop() {

    experiment_running = false;                    
	if (basic_auto_timer) basic_auto_timer->stop(); // σε περιπτωση που το πείραμα τρέχει σε auto mode, σταματάμε τον timer
    if (auto_mode_timer) auto_mode_timer->stop();
    sendThrottle(cfg.min_throttle);             
    if (experiment_controller) experiment_controller->reset();
    if (selected_controller) selected_controller->reset();
    this->resetExperiment();

    if (mode != "MANUAL") {
        mode = "MANUAL";
        emit modeChanged(mode);
    }

}

void BackendHandler::sendThrottle(int new_throttle) {
    desired_throttle = std::clamp(new_throttle, cfg.min_throttle, cfg.max_throttle);
    QString desired_throttle_payload = QString("%1:%2").arg("Throttle").arg(desired_throttle);

	if (selected_data_source == "MQTT") {
		emit publishMqtt(mqttcfg.mqtt_send_topic, desired_throttle_payload);
	}
	else if (selected_data_source == "SERIAL") {
		serial_sendCommand(desired_throttle_payload);
	}

}

void BackendHandler::changeExperimentStage(int new_experiment_stage) {
    this->experiment_stage = new_experiment_stage;
    if (this->experiment_stage == WindTunnelTransitionStage) {
        cfg.manual_transition_approved = false;
        cfg.windtunnel_transitioning = true;
        experiment_is_transitioning = true;
        emit requestWindTunnelTransition();
    }
}

void BackendHandler::execute_experiment() {

    int new_throttle = 0;

    int dt_ms = auto_mode_timer ? auto_mode_timer->interval() : 100;
    if (dt_ms <= 0) dt_ms = 100;
    double dt_sec = dt_ms / 1000.0;

    if (!experiment_running && !ending_transition) {
        changeExperimentStage(EmergencyStop);
        experiment_just_started = false;
        playAudio(100, "ExperimentCancelled");
    }
    else if ((tel.current >= cfg.current_limit) && !ending_transition) {
        changeExperimentStage(EmergencyStop);
        experiment_just_started = false;
        playAudio(100, "CurrentLimitReached");
    }
    else if (experiment_just_started) {
        syncMeasurementsFromConfig();

        playAudio(100, "ExperimentBeginning");
        experiment_just_started = false;
		// Στατικό Ή ΟΧΙ πρώτο δυναμικό -> προσπαθω να αποφυγω περιττες μεταβάσεις αλλα ταυτοχρονα να μην χαλάσω την λογική του πειράματος
        if (cfg.experiment_is_static || !cfg.first_experiment) {
                changeExperimentStage(IncrementTarget);      
        }

        else {
            changeExperimentStage(WindTunnelTransitionStage);
        }
    }

   auto& sel_meas = selected_measurement; // to choose whether i care about rpm or about current

   switch (experiment_stage) {
    
    case IncrementTarget: { // this is for changing the setpoints

        current_setpoint_index++; // paw sto epomeno setpoint kai katagrafw to index

        if (sel_meas->use_max_value_logic) sel_meas->setpoint = min(sel_meas->setpoint_step + sel_meas->setpoint, sel_meas->max_value);
        else sel_meas->setpoint += sel_meas->setpoint_step;

        sel_meas->lower_interval_bound = sel_meas->setpoint - sel_meas->interval_clemency;
        sel_meas->upper_interval_bound = sel_meas->setpoint + sel_meas->interval_clemency;

        Controller* next_controller = (current_setpoint_index <= cfg.initial_step_setpoints && step_controller) ? step_controller : selected_controller;
           
        if (next_controller != experiment_controller) {
            experiment_controller = next_controller;
            if (experiment_controller) {
                experiment_controller->reset(); // bumpless transfer
            }
        }

        if (experiment_controller) {
            experiment_controller->set_new_bounds(sel_meas->lower_interval_bound, sel_meas->upper_interval_bound);
        }
        in_bounds_elapsed_ms = 0;
        max_throttle_elapsed_ms = 0;
        changeExperimentStage(AdjustThrottle);
        break;
    }

    case AdjustThrottle: {

        double current_value = *(sel_meas->value); 
        bool in_bounds = (current_value >= sel_meas->lower_interval_bound && current_value <= sel_meas->upper_interval_bound);
            
        if (in_bounds) in_bounds_elapsed_ms += dt_ms;
        else   in_bounds_elapsed_ms = 0;

        if (tel.throttle >= cfg.max_throttle) max_throttle_elapsed_ms += dt_ms;
        else   max_throttle_elapsed_ms = 0;

        bool settled_in_bounds = (in_bounds_elapsed_ms >= IN_BOUNDS_HOLD_MS);
        bool saturated_at_max = (max_throttle_elapsed_ms >= MAX_THROTTLE_HOLD_MS);

        if (settled_in_bounds || saturated_at_max) {
            in_bounds_elapsed_ms = 0;
            max_throttle_elapsed_ms = 0;
            changeExperimentStage(StabilizeThrust);
            break;
        }

        if (experiment_controller) {
            new_throttle = experiment_controller->update(sel_meas->setpoint, current_value, tel.throttle, dt_sec);
            sendThrottle(new_throttle);
        }

        break;
    }

    case StabilizeThrust: {
        if (!stabilizing_thrust) {
            initialize_stabilizing_thrust();
            playAudio(100, "StabilizingThrust");
        }
        

        thrustSampleBuffer.append(tel.thrust);
        if (thrustSampleBuffer.size() > max_thrust_samples) {
            thrustSampleBuffer.removeFirst();
        }

        if (thrustSampleBuffer.size() < max_thrust_samples) break;

        double min_thrust = *std::min_element(thrustSampleBuffer.constBegin(), thrustSampleBuffer.constEnd());
        double max_thrust = *std::max_element(thrustSampleBuffer.constBegin(), thrustSampleBuffer.constEnd());
        double peak_to_peak_difference = max_thrust - min_thrust;

        if (peak_to_peak_difference <= cfg.thrust_clemency) {
            qDebug() << "Thrust stabilized";
            thrustSampleBuffer.clear();
            experiment_stage = RecordData;
        }
        break;
    }

    case RecordData:
        if (!sel_meas->target_value_reached) {
            playAudio(100, "TargetRPMReached");
            sel_meas->target_value_reached = true;
        }

        if (!record_data_wait_time_initialized) {
            record_data_wait_time = QDateTime::currentDateTime();
            record_data_wait_time_initialized = true;
        }

        if (record_data_wait_time.msecsTo(QDateTime::currentDateTime()) > cfg.record_data_wait_time_ms) {

            // μονο αμα χρησιμοποιω logic για max/rpm ή max current θα τελειωνει εδω -> βεβαια το current limiting ειναι αλλο κιεχει priority
            bool reached_max_target = sel_meas->use_max_value_logic && (sel_meas->setpoint >= (sel_meas->max_value - sel_meas->interval_clemency));
            bool reached_max_throttle = (tel.throttle >= cfg.max_throttle); 

            if (reached_max_target || reached_max_throttle) {

                qDebug() << "Experiment finished successfully.";
                playAudio(100, "ExperimentFinished");
                record_data_wait_time_initialized = false;
                stabilizing_thrust = false;
                sel_meas->target_value_reached = false;

                if (cfg.experiment_is_static) {
                    sendThrottle(cfg.min_throttle);
                    if (auto_mode_timer) auto_mode_timer->stop();
                    experiment_just_started = true;
                    emit experimentFinished();
                }
                else {
                    ending_transition = true;
                    if (cfg.first_experiment) cfg.first_experiment = false;
					changeExperimentStage(WindTunnelTransitionStage);
                }

                break;
            }

            record_data_wait_time_initialized = false;
            stabilizing_thrust = false;
            sel_meas->target_value_reached = false;
            changeExperimentStage(IncrementTarget);
        }
        break;

    case EmergencyStop: {
        qDebug() << "Experiment was exited by user or current limit reached";

        if (cfg.experiment_is_static) {
            sendThrottle(cfg.min_throttle);

            if (auto_mode_timer) auto_mode_timer->stop();
            emit experimentFinished();

            experiment_just_started = true;
            experiment_running = false;
            record_data_wait_time_initialized = false;
            stabilizing_thrust = false;
            sel_meas->target_value_reached = false;
            experiment_stage = IncrementTarget;
            break;
        }

        if (cfg.first_experiment) cfg.first_experiment = false;

        record_data_wait_time_initialized = false;
        sel_meas->target_value_reached = false;
        stabilizing_thrust = false;
        ending_transition = true;

        changeExperimentStage(WindTunnelTransitionStage);
        break;
    }

    case WindTunnelTransitionStage: {

        if (cfg.manual_transition_approved) {
            cfg.windtunnel_transitioning = false;
            cfg.manual_transition_approved = false;
            experiment_is_transitioning = false;

            if (ending_transition) { // αυτο ειναι στην κανονικη περιπτωση λειτουργιας
                qDebug() << "Ending calibration manually approved. Ready for next airspeed.";

                ending_transition = false;
                experiment_just_started = true;
                experiment_running = false;

                if (auto_mode_timer) auto_mode_timer->stop();
                emit experimentFinished(); // για να μου πεταξει tabaki 
            }
            else { // αυτο ειναι σε περιπτωση που κανω μεταβατικο σταδιο στην αρχη
                qDebug() << "Initial transition manually approved. Starting experiment steps.";
                changeExperimentStage(IncrementTarget);
            }
            break;
        }
        // otan mpainw edw tha yparxei ena window me to opoio tha anamenetai o xeirisths na kanei approve gia na pame parakatw

		double current_stabilize_value = tel.thrust; // σταθεροποιούμενη τιμή για το transition, μπορεί να είναι thrust ή rpm ανάλογα με την περίπτωση
		double stabilize_target_threshold = cfg.stabilize_target_threshold; // κατώφλι στόχος για το transition, μπορεί να είναι thrust ή rpm ανάλογα με την περίπτωση
		double clemency = cfg.thrust_clemency; // ανοχή για το transition, μπορεί να είναι thrust ή rpm ανάλογα με την περίπτωση

        if (experiment_controller != step_controller) {
            if (experiment_controller) experiment_controller->reset();
            experiment_controller = step_controller; // Στο stage αυτο χρησιμοποιω hardcoded step controller 
        }

        experiment_controller->set_new_bounds(stabilize_target_threshold - clemency, stabilize_target_threshold + clemency);
        new_throttle = experiment_controller->update(stabilize_target_threshold, current_stabilize_value, tel.throttle, dt_sec);
        sendThrottle(new_throttle);

        break;
    }
    }
}

void BackendHandler::resetExperiment() {
    experiment_stage = IncrementTarget;
    experiment_just_started = true;
    stabilizing_thrust = false;
    ending_transition = false;
    record_data_wait_time_initialized = false;
    experiment_is_transitioning = false;
    cfg.windtunnel_transitioning = false;
    cfg.manual_transition_approved = false;
    thrustSampleBuffer.clear();
    max_throttle_elapsed_ms = 0; 

    current_setpoint_index = 0;
    in_bounds_elapsed_ms = 0;

    if (experiment_controller) {
        experiment_controller->reset();
        experiment_controller = nullptr;
    }

    if (selected_measurement) {
        selected_measurement->setpoint = 0.0;
        selected_measurement->target_value_reached = false;
    }
}

QString BackendHandler::getPresetsFilePath() const {
    QFileInfo fi(save_file_path);
    QString dir = fi.absolutePath();
    if (dir.isEmpty()) dir = QCoreApplication::applicationDirPath();
    return QDir(dir).filePath("controller_presets.json");
}

bool BackendHandler::savePresetsToFile() const {
    QJsonArray arr;
    for (const auto& preset : controller_presets) {
        arr.append(preset.toJson());
    }
    QFile file(getPresetsFilePath());
    if (!file.open(QIODevice::WriteOnly)) {
        qWarning() << "Failed to save presets to" << getPresetsFilePath();
        return false;
    }
    file.write(QJsonDocument(arr).toJson(QJsonDocument::Indented));
    return true;
}

bool BackendHandler::loadPresetsFromFile() {
    QFile file(getPresetsFilePath());
    if (!file.exists() || !file.open(QIODevice::ReadOnly)) return false;

    QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isArray()) return false;

    controller_presets.clear();
    for (const QJsonValue& val : doc.array()) {
        ControllerPreset p = ControllerPreset::fromJson(val.toObject());
        if (!p.name.isEmpty()) controller_presets.insert(p.name, p);
    }
    return true;
}

void BackendHandler::startLiveTuning(const QString& targetMode, double setpoint) {
    if (experiment_running) return; // Δεν παρεμβαίνουμε σε ενεργό experiment

    tuning_target_mode = targetMode;
    if (targetMode == "Current") target_current = std::clamp(setpoint, 0.0, cfg.max_current);
    else                         target_rpm = std::clamp(setpoint, 0.0, static_cast<double>(cfg.max_rpm));

    if (mode != "AUTO") {
        mode = "AUTO";
        if (selected_controller) selected_controller->reset();
        emit modeChanged(mode);
    }
    if (basic_auto_timer && !basic_auto_timer->isActive()) {
        basic_auto_timer->start();
    }
}

void BackendHandler::stopLiveTuning() {
    if (basic_auto_timer) basic_auto_timer->stop();
    sendThrottle(cfg.min_throttle);
    if (selected_controller) selected_controller->reset();
    if (mode != "MANUAL") {
        mode = "MANUAL";
        emit modeChanged(mode);
    }
}