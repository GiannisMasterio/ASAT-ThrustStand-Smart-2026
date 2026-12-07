#ifndef BACKENDHANDLER_H
#define BACKENDHANDLER_H

#include <random>
#include "constants.h"
#include "AutoControl.h"
#include "AudioHandler.h"
#include <QSerialPort>
#include "VarState.h"
#include <QRegularExpression>

struct LogEntry {
    double timeInSeconds = 0.0;
    double thrust = 0.0, voltage = 0.0, current = 0.0, rpm = 0.0;
    double throttle = 0.0, power = 0.0, aoa = 0.0, airspeed = 0.0, torque = 0.0;
    QString propName;
};

enum ExperimentStage {
    IncrementRPMTarget,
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
       
    ~BackendHandler() override = default;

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

    Controller* active_controller = nullptr;
    StepController* step_controller = nullptr;
    PidController* pid_controller = nullptr;
    ADRCController* adrc_controller = nullptr;

    AudioHandler* audio_handler = nullptr;

    QMap<QString, Controller*> registered_controllers; 

    QString getMode() const { return mode; }
    double getTargetRpm() const { return target_rpm; }
    void applySliderControlValue(int value);

    void startSamplingforTorque(const QString& samplingName,
        std::function<void(std::array<double, 3>)> onComplete, std::function<void(const QString&)> onError,
        int totalSamples = 15, int intervalMs = 100);
       
    void registerController(const QString& name, Controller* controller);
    void setActiveController(const QString& name);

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
    bool log_only_during_experiment = true;
    bool experiment_is_transitioning = false;
    bool experiment_is_static = false;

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
    double target_rpm = 0;
    int desired_throttle = MIN_THROTTLE;

    double lower_rpm_bound = 0;
    double upper_rpm_bound = 0;

    QString mode;

private:
    QString function_mode = "Basic";
    bool experiment_just_started = true;
    bool max_throttle_reached = false;
    bool stabilizing_thrust = false;
    bool target_rpm_reached = false;
    bool ending_transition = false;

    double battery_removed_voltage_value = 12.8;

    int record_data_wait_time_ms = RECORD_DATA_WAIT_TIME_MS;
    int thrust_stab_wait_time_ms = THRUST_STAB_WAIT_TIME_MS;
    int transition_stab_wait_time_ms = 3000;

    QTimer* mqtt_data_timer = nullptr;
    QTimer* basic_auto_timer = nullptr;

    int max_thrust_samples = 0;
    int max_transition_samples = 0;
    bool is_sampling = false;

    int experiment_stage = IncrementRPMTarget; // το αρχικοποιώ σε αυτήν την κατάσταση

    int transition_delay_ms = TRANSITION_DELAY_TIME_MS;

    double calibrate_current(double value);
    double calibrate_thrust(double value);
    double calibrate_torque(double raw_l1, double raw_l3);

    double RPMFilter(double new_rpm);

    void publishThrottle(int new_throttle);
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
