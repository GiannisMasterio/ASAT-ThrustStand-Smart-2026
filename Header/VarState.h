#ifndef VARSTATE_H
#define VARSTATE_H

#include <QString>
#include "Constants.h"
#include "MqttClient.h"

struct TelemetryData {
    double thrust = 0.0;
    double rpm = 0.0;
    double current = 0.0;
    double voltage = 0.0;
    int throttle = MIN_THROTTLE;
    double power = 0.0;
    double torque = 0.0;
};

struct ExperimentConfig {
    QVector<QString> propeller_list = {
    "10x8 APC (-)", "10x10 APC (-)", "10x12 APC (-)", "11x8 APC (+)", "11x10 APC (+)", "11x12 APC (-)", "12x8 APC (+)",
    "12x10 APC + Carbon", "12x12 APC (+)", "13x6 APC (-) + Carbon", "13x6.5 APC (+)", "13x8 APC (+) + Carbon (-)",
    "13x10 APC (+) Pusher", "14x8 APC (-) + Carbon", "14x10 APC (+) Pusher", "15x8 APC (-)"
    };

    QStringList aoa_list = { "0", "5", "6", "8", "10", "15" };
    QString propeller_name = "10x8 APC (-)";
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
    bool experiment_is_static = false;
    bool log_only_during_experiment = true;
    bool windtunnel_transitioning = false;
    bool use_max_rpm_logic = false;
    bool manual_transition_approved = false; // this variable controls when the windtunnel transition is considered stable enough to proceed to the next stage, users sets this

    QString experiment_target_mode = "RPM"; // "RPM" ή "Current"
    double current_step = 15.0;
    double max_current = 30.0;
    double current_clemency = 1;
    bool use_max_current_logic = true;

    int initial_step_setpoints = 1; // αυτα τα αρχικα setpoints θα δουλευουνε με step controller
};

struct CalibrationConfig {

    // --- Current ---
    static constexpr double current_lsb_user_esp = 0.00003688; // Default value for the current LSB used by the ESP32 ADC, in Amperes per bit
    double current_lsb_user_selected = 0.00003688;
    double current_offset = 0.0;
    bool manual_current_calibration = false;

    // --- Thrust (Load Cell: L2 + L1/L3 cross-talk) ---
    bool manual_thrust_calibration = true;
    double thrust_calibration_factor = -182.1386;   // steps / gram (ισοδύναμο με 1 / A2) - anti na brw ton A2 briskw ayto
    double mat_A1 = 0.0;                            // Cross-talk coefficient για (l1 + l3) σε grams / step
    double tare_thrust_offset = -476535.9;          // raw zero (L2)
    double direction_sign = 1.0;
    bool enable_thrust_lut = false;
    std::vector<std::pair<double, double>> thrust_lut = { // Look-Up Table -- gia ECC - post process diorthwseis sto thrust
        { 0.0,    0.0 },
        { 346.0,  338.0 },
        { 582.0,  586.0 },
        { 848.0,  859.0 },
        { 1116.5, 1102.0 },
        { 1371.5, 1358.0 },
        { 1703.0, 1628.0 },
        { 2269.0, 2244.0 },
        { 2509.0, 2488.0 }
    };

    double applyThrustLut(double measured_grams) const {

        if (thrust_lut.size() < 2) return measured_grams;

        double sign = (measured_grams < 0.0) ? -1.0 : 1.0;
        double x = std::abs(measured_grams);

        if (x <= thrust_lut.front().first)
            return sign * thrust_lut.front().second;

        for (size_t i = 0; i + 1 < thrust_lut.size(); ++i) {
            double x0 = thrust_lut[i].first, y0 = thrust_lut[i].second;
            double x1 = thrust_lut[i + 1].first, y1 = thrust_lut[i + 1].second;
            if (x <= x1) {
                double t = (x - x0) / (x1 - x0);
                return sign * (y0 + t * (y1 - y0));
            }
        }

        const auto& p0 = thrust_lut[thrust_lut.size() - 2];
        const auto& p1 = thrust_lut[thrust_lut.size() - 1];
        double slope = (p1.second - p0.second) / (p1.first - p0.first);
        return sign * (p1.second + slope * (x - p1.first));
    }

    // --- Torque (Load Cells: L1 & L3 + L2 cross-talk) ---
    bool manual_torque_calibration = true;
    double tare_l1 = -225735.5;                     // raw zero (L1)
    double tare_l3 = -175569.7;                     // raw zero (L3)
    double geom_a_cm = 2.0;                         // Απόσταση κέντρου άξονα από L1/L3 (cm)
    double geom_l_cm = 10.0;                        // Μήκος βραχίονα βαθμονόμησης (cm)
    double mat_B1 = 0.00000171;                     // Συντελεστής για (K*l1 + l3)
    double mat_B2 = -0.00000013;                    // Συντελεστής για l2 (raw thrust)
    double torque_direction_sign = 1.0;

    // --- Last Raw Readings ---
    double last_raw_l1 = 0.0;
    double last_raw_thrust = 0.0;                   // L2
    double last_raw_l3 = 0.0;

    // --- Cross-Talk Reference Measurements ---
    bool has_thrust_ref = true;
    double ref_T_l1 = 0.0;
    double ref_T_l2 = -199693.2;
    double ref_T_l3 = -15181.4;
    double ref_T_grams = 1096.38;                   // [ΝΕΟ] Βάρος (g) του ref_T (από -199693.2 / -182.1386)

    bool has_torque_ref = false;                    // [ΝΕΟ] Για να υπολογίζεται το cross-talk με όποια σειρά κι αν γίνει το calibration
    double ref_Q_l1 = 0.0;                          // [ΝΕΟ]
    double ref_Q_l2 = 0.0;                          // [ΝΕΟ]
    double ref_Q_l3 = 0.0;                          // [ΝΕΟ]
    double ref_Q_Nm = 0.0;                          // [ΝΕΟ]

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
    double wc = 1.5;
    double wo = 5.0;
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