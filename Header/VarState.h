#ifndef VARSTATE_H
#define VARSTATE_H

#include <QString>
#include "constants.h"
#include "mqttclient.h"

struct TelemetryData {
    double thrust = 0.0;
    double rpm = 0.0;
    double current = 0.0;
    double voltage = 0.0;
    int throttle = MIN_THROTTLE;
    double power = 0.0;
    double torque = 0.0;
    double torque_raw1 = 0.0;
    double torque_raw2 = 0.0;
};

struct ExperimentConfig {
    QVector<QString> propeller_list = {
        "12x6","12x10","13x7","10x6","12x7","13x8","10x6","10x6E","10x7", "12x7",
        "13x6.5","13x8e", "1 x 16x12E","2 x 16x14","1 x 15x13.5","1 x 15x11",
        "1 x 15x12","2 x 14x14E","2 x 14x14N","2 x 14x14","1 x 14x12","2 x 14x13N",
        "2 x 14x13","2 x 14x13.5","2 x 13x11","1 x 13x13","1 x 13x10E","12x8e","13x11","11x10e"
    };
    QStringList aoa_list = { "0", "5", "6", "8", "10", "15" };
    QString propeller_name = "12x6";
    double angle_of_attack = DEFAULT_AOA;
    double airspeed = DEFAULT_AIRSPEED;

    double current_limit = 40.0;
    int min_throttle = MIN_THROTTLE;
    int max_throttle = MAX_THROTTLE;
    unsigned int max_rpm = MAX_RPM;

    int rpm_clemency = RPM_CLEMENCY;
    int rpm_step = RPM_STEP;
    double thrust_clemency = THRUST_CLEMENCY;
    int throttle_increase_step = INCREASE_THROTTLE_STEP;
    double stabilize_target_threshold = 0.0;

    int record_data_wait_time_ms = RECORD_DATA_WAIT_TIME_MS;
    int thrust_stab_wait_time_ms = THRUST_STAB_WAIT_TIME_MS;
    int transition_stab_wait_time_ms = 3000;
    int transition_delay_ms = TRANSITION_DELAY_TIME_MS;

    bool first_experiment = true;
    bool last_experiment = false;
    bool experiment_is_static = false;
    bool log_only_during_experiment = true;
    bool windtunnel_transitioning = false;
    bool use_max_rpm_logic = false;
    bool manual_transition_approved = false; // this variable controls when the windtunnel transition is considered stable enough to proceed to the next stage, users sets this
};

struct CalibrationConfig {
    // --- Current ---
	static constexpr double current_lsb_user_esp = 0.00003688; // Default value for the current LSB used by the ESP32 ADC, in Amperes per bit
    double current_lsb_user_selected = 0.00003688;
    double current_offset = 0.0;
    bool manual_current_calibration = false;

    // --- Thrust (Load Cell: L2) ---
    bool manual_thrust_calibration = true;
    bool auto_tare_thrust_at_begin = false;
    double thrust_calibration_factor = 0.4485;   // steps / gram
    double tare_newton_offset = 38468.909;       // raw zero (L2)
    double direction_sign = -1.0;
    double thrust_offset = 0.0;
    
    // --- Torque (Load Cells: L1 & L3) ---
    bool manual_torque_calibration = true;
    double torque_calibration_factor = 1.0;      // steps / N·m
    double tare_l1 = 0.0;                        // raw zero (L1)
    double tare_l3 = 0.0;                        // raw zero (L3)
    double geom_a_cm = 3.5;                      // Απόσταση κέντρου άξονα από L1/L3 (cm)
    double geom_l_cm = 9.0;                      // Μήκος βραχίονα βαθμονόμησης (cm)
    double mat_B1 = 0.0;          // Συντελεστής για (K*l1 + l3)
    double mat_B2 = 0.0;          // Συντελεστής για l2 (raw thrust)
    double torque_offset = 0.0;

    double last_raw_l1 = 0.0;
    double last_raw_thrust = 0.0; // L2
    double last_raw_l3 = 0.0;

    bool has_thrust_ref = false;
    double ref_T_l1 = 0.0;
    double ref_T_l2 = 0.0;
    double ref_T_l3 = 0.0;

    // --- Physics ---
    double gravity = 9.81;
};

struct ControllerConfig {

    // Step Controller
    int throttle_step = INCREASE_THROTTLE_STEP;

    // PID Controller
    double Kp = 0.5;
    double Ki = 0.05;
    double Kd = 0.01;
    double initial_i_term = 0.0;
    double clamping_authority = 0.3;
    int anti_windup_technique = 0; // 0: IntegralClamping, 1: ConditionalIntegration, 2: SimpleTaring

    // ADRC Controller
    double b0 = 10.0;
    double wc = 5.0;
    double wo = 20.0;
};

struct MqttConfig {
    QString mqtt_receive_topic = DEFAULT_MQTT_RECEIVE_TOPIC;
    QString mqtt_send_topic = DEFAULT_MQTT_SEND_TOPIC;
    int mqtt_port = DEFAULT_MQTT_PORT;
    MqttClient* mqtt_client = nullptr;
    QString mqtt_broker = DEFAULT_MQTT_BROKER;
    QByteArray last_mqtt_data;
};

#endif