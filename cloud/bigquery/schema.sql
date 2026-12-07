CREATE SCHEMA IF NOT EXISTS `furnace-controller.furnace_telemetry`;

CREATE TABLE IF NOT EXISTS `furnace-controller.furnace_telemetry.telemetry_readings` (
  recorded_at          TIMESTAMP NOT NULL,
  device_id            STRING,
  uptime_sec           INT64,
  using_simulation     BOOL,
  operating_status     STRING,
  operating_mode       STRING,
  furnace_stage        STRING,
  blower_speed         STRING,
  blower_rpm           INT64,
  blower_airflow_cfm   INT64,
  blower_watts         FLOAT64,
  supply_temp_f        FLOAT64,
  return_temp_f        FLOAT64,
  delta_t_f            FLOAT64,
  supply_air_temp_f    FLOAT64,
  room_temp_f          FLOAT64,
  room_temp_valid      BOOL,
  outside_temp_f       FLOAT64,
  outside_temp_valid   BOOL,
  desired_room_temp_f  FLOAT64,
  ion_setpoint_f       FLOAT64
)
PARTITION BY DATE(recorded_at)
CLUSTER BY operating_status, furnace_stage;
