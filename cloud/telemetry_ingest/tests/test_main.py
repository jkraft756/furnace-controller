import os
import sys
from unittest.mock import MagicMock, patch

import pytest
from flask import Flask

sys.path.insert(0, os.path.abspath(os.path.join(os.path.dirname(__file__), "..")))
import main as telemetry_main  # noqa: E402

SAMPLE_PAYLOAD = {
    "device_id": "esp32s3-14c19fc92c00",
    "uptime_sec": 1234,
    "using_simulation": True,
    "operating_status": "WOOD_BLOWER_HEATING",
    "operating_mode": "AUTO_WOOD_CO_CONTROLLER",
    "furnace_stage": "OFF",
    "blower_speed": "MED_SPEED",
    "blower_rpm": 820,
    "blower_airflow_cfm": 650,
    "blower_watts": 145.5,
    "supply_temp_f": 162.4,
    "return_temp_f": 141.2,
    "delta_t_f": 21.2,
    "supply_air_temp_f": 112.8,
    "room_temp_f": 68.5,
    "room_temp_valid": True,
    "outside_temp_f": 28.1,
    "outside_temp_valid": True,
    "desired_room_temp_f": 70.0,
    "ion_setpoint_f": 69.0,
}


@pytest.fixture
def flask_app():
    app = Flask(__name__)

    @app.route("/", methods=["GET", "POST"])
    def index():
        from flask import request
        return telemetry_main.ingest_telemetry(request)

    return app


@pytest.fixture(autouse=True)
def env_setup(monkeypatch):
    monkeypatch.setenv("ALLOWED_IP_CIDR", "216.26.121.0/24,10.20.30.0/24")
    monkeypatch.setenv("TELEMETRY_API_KEY", "test-secret-key-12345")
    monkeypatch.setenv("GCP_PROJECT", "furnace-controller")
    monkeypatch.setenv("BQ_DATASET", "furnace_telemetry")
    monkeypatch.setenv("BQ_TABLE", "telemetry_readings")


def test_disallowed_ip_returns_403(flask_app):
    client = flask_app.test_client()
    resp = client.post(
        "/",
        json=SAMPLE_PAYLOAD,
        headers={"X-Forwarded-For": "8.8.8.8", "X-API-Key": "test-secret-key-12345"},
    )
    assert resp.status_code == 403


def test_empty_allowed_cidr_fails_closed_403(flask_app, monkeypatch):
    monkeypatch.setenv("ALLOWED_IP_CIDR", "")
    client = flask_app.test_client()
    resp = client.post(
        "/",
        json=SAMPLE_PAYLOAD,
        headers={"X-Forwarded-For": "216.26.121.225", "X-API-Key": "test-secret-key-12345"},
    )
    assert resp.status_code == 403


def test_missing_api_key_returns_401(flask_app):
    client = flask_app.test_client()
    resp = client.post(
        "/",
        json=SAMPLE_PAYLOAD,
        headers={"X-Forwarded-For": "216.26.121.225"},
    )
    assert resp.status_code == 401


def test_invalid_api_key_returns_401(flask_app):
    client = flask_app.test_client()
    resp = client.post(
        "/",
        json=SAMPLE_PAYLOAD,
        headers={"X-Forwarded-For": "216.26.121.225", "X-API-Key": "wrong-key"},
    )
    assert resp.status_code == 401


def test_get_method_returns_405(flask_app):
    client = flask_app.test_client()
    resp = client.get("/")
    assert resp.status_code == 405


def test_invalid_json_returns_400(flask_app):
    client = flask_app.test_client()
    resp = client.post(
        "/",
        data="not-json",
        content_type="application/json",
        headers={"X-Forwarded-For": "216.26.121.225", "X-API-Key": "test-secret-key-12345"},
    )
    assert resp.status_code == 400


def test_valid_request_inserts_bigquery_row(flask_app):
    mock_bq = MagicMock()
    mock_bq.insert_rows_json.return_value = []

    with patch.object(telemetry_main, "get_bq_client", return_value=mock_bq):
        client = flask_app.test_client()
        resp = client.post(
            "/",
            json=SAMPLE_PAYLOAD,
            headers={
                "X-Forwarded-For": "10.20.30.44, 172.16.0.1",
                "X-API-Key": "test-secret-key-12345",
            },
        )

    assert resp.status_code == 200
    body = resp.get_json()
    assert body["status"] == "ok"
    assert "recorded_at" in body

    mock_bq.insert_rows_json.assert_called_once()
    table_id, rows = mock_bq.insert_rows_json.call_args[0]
    assert table_id == "furnace-controller.furnace_telemetry.telemetry_readings"
    assert len(rows) == 1
    row = rows[0]
    for key in SAMPLE_PAYLOAD:
        assert row[key] == SAMPLE_PAYLOAD[key]
    assert isinstance(row["recorded_at"], str) and len(row["recorded_at"]) > 0


def test_bigquery_error_returns_500(flask_app):
    mock_bq = MagicMock()
    mock_bq.insert_rows_json.return_value = [{"index": 0, "errors": ["invalid"]}]

    with patch.object(telemetry_main, "get_bq_client", return_value=mock_bq):
        client = flask_app.test_client()
        resp = client.post(
            "/",
            json=SAMPLE_PAYLOAD,
            headers={"X-Forwarded-For": "216.26.121.225", "X-API-Key": "test-secret-key-12345"},
        )

    assert resp.status_code == 500
