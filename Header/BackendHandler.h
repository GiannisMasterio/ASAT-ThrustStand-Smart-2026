#ifndef BACKENDHANDLER_H
#define BACKENDHANDLER_H

#include <random>
#include "constants.h"
#include "AutoControl.h"
#include "AudioHandler.h"
#include <QSerialPort>
#include "VarState.h"
#include <QRegularExpression>

#include <QJsonObject>
#include <QJsonArray>
#include <QJsonDocument>

struct ControllerPreset {
    QString name;             // π.χ. "RPM - 12in Prop"
    QString controller_type;  // "PID Controller", "ADRC Controller", "Step Controller"
    QString measurement_type; // "RPM" ή "Current"
    QMap<QString, double> params;

    QJsonObject toJson() const {
        QJsonObject obj;
        obj["name"] = name;
        obj["controller_type"] = controller_type;
        obj["measurement_type"] = measurement_type;
        QJsonObject pObj;
        for (auto it = params.constBegin(); it != params.constEnd(); ++it)
            pObj[it.key()] = it.value();
        obj["params"] = pObj;
        return obj;
    }

    static ControllerPreset fromJson(const QJsonObject& obj) {
        ControllerPreset p;
        p.name = obj["name"].toString();
        p.controller_type = obj["controller_type"].toString();
        p.measurement_type = obj["measurement_type"].toString("RPM");
        QJsonObject pObj = obj["params"].toObject();
        for (auto it = pObj.constBegin(); it != pObj.constEnd(); ++it)
            p.params.insert(it.key(), it.value().toDouble());
        return p;
    }
};

struct LogEntry {
    double timeInSeconds = 0.0;
    double thrust = 0.0, voltage = 0.0, current = 0.0, rpm = 0.0;
    double throttle = 0.0, power = 0.0, aoa = 0.0, airspeed = 0.0, torque = 0.0;
    QString propName;
};

struct MeasurementValue {
    double* value = nullptr;
    double setpoint_step;
    double setpoint;
    double max_value;
    double interval_clemency = 40;
    double lower_interval_bound = 0;
    double upper_interval_bound = 100;
    bool use_max_value_logic = false;
    bool target_value_reached = false;
};

enum ExperimentStage {
    IncrementTarget,
    AdjustThrottle,
    StabilizeThrust,
    RecordData,
    EmergencyStop ,
    WindTunnelTransitionStage
};

class BackendHandler : public QObject
{
    Q_OBJECT

public:

    explicit BackendHandler(QObject* parent, QObject* defaultValue);
       
    ~BackendHandler() override;

    ExperimentStage getExperimentStage() const {
        return static_cast<ExperimentStage>(experiment_stage);
    }

    QMap<QString, QPair<unsigned int, unsigned int>> mode_value_limits;

    void execute_experiment();
    void resetExperiment();
    void updateTelemetry(QMap<QString, double> value_keeper);
    void executeEmergencyStop();

    TelemetryData tel;
    ExperimentConfig cfg;
    CalibrationConfig cal;
    MqttConfig mqttcfg;
    ControllerConfig ctrl_cfg;

    Controller* selected_controller = nullptr;      // Controller Choosen
    Controller* experiment_controller = nullptr;  // Αυτό που τρέχει experiment

    StepController* step_controller = nullptr;
    PidController* pid_controller = nullptr;
    ADRCController* adrc_controller = nullptr;

    MeasurementValue* selected_measurement;
    MeasurementValue rpm_measurement;
    MeasurementValue current_measurement;

    AudioHandler* audio_handler = nullptr;

    QMap<QString, ControllerPreset> controller_presets;
    QString active_preset_name;

    // Για live tuning σε RPM ή Current (εκτός experiment)
    QString tuning_target_mode = "RPM";   // "RPM" ή "Current"
    double target_current = 0.0;

    QString getPresetsFilePath() const;
    bool savePresetsToFile() const;
    bool loadPresetsFromFile();

    void startLiveTuning(const QString& targetMode, double setpoint);
    void stopLiveTuning();

    QMap<QString, Controller*> registered_controllers; 

    QString getMode() const { return mode; }
    double getTargetRpm() const { return target_rpm; }
    void applySliderControlValue(int value);

    void startSamplingforTorque(const QString& samplingName,
        std::function<void(std::array<double, 3>)> onComplete, std::function<void(const QString&)> onError,
        int totalSamples = 15, int intervalMs = 100);
       
    void registerController(const QString& name, Controller* controller);
    void setSelectedController(const QString& name);

    void playAudio(int volume, QString audio_tag);
    bool isSoundPlaying(QString audio);
    void setSoundStatus(bool sound_status);

    void start_mqtt();
    void disconnect_mqtt();
    void change_mqtt_topic();

    void set_function_mode(QString new_function_mode);
    QString get_function_mode();

    QStringList getAvailablePorts();
    bool connectSerial(const QString& portName, int baudrate);
    bool isSerialConnected() const;

    void receiveTelemetry(const QString& data, QString source);

    void initLogFile();
    void logToFile(bool status);

    double getThrottlePercentage(int current_throttle);

    QTimer* auto_mode_timer = nullptr;

    QStringList baudrates = { "300", "1200", "2400", "4800", "9600", "14400", "19200", "38400", "57600", "115200" };

    QString selected_propeller;

    bool experiment_running = false;
    bool experiment_is_transitioning = false;

    int audio_click_sfx_volume = 70;

    // QString log_file_path = "ASAT ThrustStand Records.csv"; -- Old System
    QString log_directory = "Logs"; // -- New System,
    QString getCurrentLogFilePath() const;
    QString save_file_path = "ASAT ThrustStandSmart Save.txt";
    QFile* log_file = nullptr;
    QFile* save_file = nullptr;

    QString selected_data_source = "MQTT";

    int logIntervalMs = 500;

    bool running = true;
    bool process_begin = false;
    bool unsaved_settings_changes = false;
    bool is_armed = false;
    bool soundOn = true;

    bool write_logs = false;

    bool use_rpm_filter = false;
    QVector<double> rpm_buffer; //used for rpm filtering
    int rpm_filter_window = 8;

    QSerialPort* serial_port = nullptr;
    QString serial_com_port_tag;

    int serial_baudrate = 9600;

    QTimer* simulator_timer = nullptr;
    double sim_actual_rpm = 0.0;
    double sim_actual_airspeed = 0.0;
    std::mt19937 rng{ std::random_device{}() };

    void syncMeasurementsFromConfig();
protected:

    QDateTime stage3_start_time;
    QDateTime record_data_wait_time;
    QDateTime initial_delay_start_time;

    bool record_data_wait_time_initialized = false;
    bool initial_delay_initialized = false;

    QVector<double> thrustSampleBuffer;
    QVector<double> transitionSampleBuffer;

    const int MONITOR_DURATION_MS = 3000;

    double slider_stored_value;
    int desired_throttle = MIN_THROTTLE;

    QString mode;

private:
    int current_setpoint_index = 0;

    int in_bounds_elapsed_ms = 0;
    static constexpr int IN_BOUNDS_HOLD_MS = 1200;

    int max_throttle_elapsed_ms = 0;
    static constexpr int MAX_THROTTLE_HOLD_MS = 2500;

    QString function_mode = "Basic";
    bool experiment_just_started = true;
    bool max_throttle_reached = false;
    bool stabilizing_thrust = false;

    bool ending_transition = false;

    double battery_removed_voltage_value = 12.8;

    int transition_stab_wait_time_ms = 3000;

    QTimer* mqtt_data_timer = nullptr;
    QTimer* basic_auto_timer = nullptr;

    int max_thrust_samples = 0;
    int max_transition_samples = 0;
    bool is_sampling = false;

    double target_rpm = 0.0;

    int experiment_stage = IncrementTarget; // το αρχικοποιώ σε αυτήν την κατάσταση

    double calibrate_current(double value);
    double calibrate_thrust(double value);
    double calibrate_torque(double raw_l1, double raw_l3);

    double RPMFilter(double new_rpm);

    void sendThrottle(int new_throttle);
    void changeExperimentStage(int new_experiment_stage);
   
    void initialize_stabilizing_thrust();
signals:
    void publishMqtt(const QString& topic, const QString& payload);
    void modeChanged(const QString& newMode);

    void experimentFinished();

    void mqttSendTopicChanged(const QString& newTopic);
    
    void telemetryUpdated();
    void armedStateChanged(bool armed);
	void requestWindTunnelTransition();
    void loggingStateChanged(bool logging);

    void requestSliderWindow();

public slots:

    void manualToggleBasicMode(int state);
    void handleAutoMode();
    
    void setValue(double newValue) { slider_stored_value = newValue; }

    void updateMqttSendTopic(const QString& newTopic);

    void onMqttConnected();
    void onMqttDisconnected();
    void onMqttMessageReceived(const QString& message);

    void updateMqttData();
    void chooseLogLocation();
    void openLogFile();

    void confirmPort();
    void serial_sendCommand(QString command);
    void handleSerial(bool status);
    void readSerialData();

    void publishMqttMessage(const QString& topic, const QString& payload);
};

#endif
