import hmac
import ipaddress
import logging
import os
from datetime import datetime, timezone
from typing import Any, Optional

import functions_framework
from flask import Request, jsonify
from google.cloud import bigquery

logging.basicConfig(level=logging.INFO)
logger = logging.getLogger(__name__)

_bq_client: Optional[bigquery.Client] = None


def get_bq_client() -> bigquery.Client:
    """Return a cached BigQuery client instance."""
    global _bq_client
    if _bq_client is None:
        project = os.environ.get("GCP_PROJECT", "furnace-controller")
        _bq_client = bigquery.Client(project=project)
    return _bq_client


def extract_client_ip(request: Request) -> str:
    """Extract the originating client IP from X-Forwarded-For or remote_addr."""
    xff = request.headers.get("X-Forwarded-For", "")
    if xff:
        # X-Forwarded-For may contain a comma-separated chain; leftmost is original client.
        return xff.split(",")[0].strip()
    return (request.remote_addr or "").strip()


def is_ip_allowed(client_ip: str, allowed_cidrs_raw: str) -> bool:
    """Check whether client_ip belongs to any CIDR in a comma-separated list."""
    if not client_ip or not allowed_cidrs_raw:
        return False

    try:
        ip_obj = ipaddress.ip_address(client_ip)
    except ValueError:
        return False

    for raw_cidr in allowed_cidrs_raw.split(","):
        cidr = raw_cidr.strip()
        if not cidr:
            continue
        try:
            net = ipaddress.ip_network(cidr, strict=False)
        except ValueError:
            logger.warning("Ignoring invalid CIDR in ALLOWED_IP_CIDR: %s", cidr)
            continue
        if ip_obj.version == net.version and ip_obj in net:
            return True

    return False


def _to_float(val: Any) -> Optional[float]:
    if val is None or isinstance(val, bool):
        return None
    try:
        return float(val)
    except (TypeError, ValueError):
        return None


def _to_int(val: Any) -> Optional[int]:
    if val is None or isinstance(val, bool):
        return None
    try:
        return int(val)
    except (TypeError, ValueError):
        return None


def _to_bool(val: Any) -> Optional[bool]:
    if isinstance(val, bool):
        return val
    return None


def _to_str(val: Any) -> Optional[str]:
    if val is None:
        return None
    return str(val)


def build_bigquery_row(payload: dict[str, Any]) -> dict[str, Any]:
    """Normalize an incoming telemetry JSON payload into a BigQuery row dict."""
    recorded_at = payload.get("recorded_at")
    if not isinstance(recorded_at, str) or not recorded_at.strip():
        recorded_at = datetime.now(timezone.utc).isoformat()

    return {
        "recorded_at": recorded_at,
        "device_id": _to_str(payload.get("device_id")),
        "uptime_sec": _to_int(payload.get("uptime_sec")),
        "using_simulation": _to_bool(payload.get("using_simulation")),
        "operating_status": _to_str(payload.get("operating_status")),
        "operating_mode": _to_str(payload.get("operating_mode")),
        "furnace_stage": _to_str(payload.get("furnace_stage")),
        "blower_speed": _to_str(payload.get("blower_speed")),
        "blower_rpm": _to_int(payload.get("blower_rpm")),
        "blower_airflow_cfm": _to_int(payload.get("blower_airflow_cfm")),
        "blower_watts": _to_float(payload.get("blower_watts")),
        "supply_temp_f": _to_float(payload.get("supply_temp_f")),
        "return_temp_f": _to_float(payload.get("return_temp_f")),
        "delta_t_f": _to_float(payload.get("delta_t_f")),
        "supply_air_temp_f": _to_float(payload.get("supply_air_temp_f")),
        "room_temp_f": _to_float(payload.get("room_temp_f")),
        "room_temp_valid": _to_bool(payload.get("room_temp_valid")),
        "outside_temp_f": _to_float(payload.get("outside_temp_f")),
        "outside_temp_valid": _to_bool(payload.get("outside_temp_valid")),
        "desired_room_temp_f": _to_float(payload.get("desired_room_temp_f")),
        "ion_setpoint_f": _to_float(payload.get("ion_setpoint_f")),
    }


@functions_framework.http
def ingest_telemetry(request: Request):
    """HTTP Cloud Function entrypoint for furnace telemetry ingestion."""
    if request.method != "POST":
        return jsonify({"error": "method_not_allowed"}), 405

    allowed_cidrs = os.environ.get("ALLOWED_IP_CIDR", "")
    client_ip = extract_client_ip(request)
    if not is_ip_allowed(client_ip, allowed_cidrs):
        logger.warning("Rejected request from disallowed IP: %s", client_ip)
        return jsonify({"error": "forbidden"}), 403

    expected_key = os.environ.get("TELEMETRY_API_KEY", "")
    provided_key = request.headers.get("X-API-Key", "")
    if not expected_key or not provided_key or not hmac.compare_digest(provided_key, expected_key):
        logger.warning("Rejected request with invalid API key from IP: %s", client_ip)
        return jsonify({"error": "unauthorized"}), 401

    payload = request.get_json(silent=True)
    if not isinstance(payload, dict):
        return jsonify({"error": "invalid_json"}), 400

    row = build_bigquery_row(payload)

    project = os.environ.get("GCP_PROJECT", "furnace-controller")
    dataset = os.environ.get("BQ_DATASET", "furnace_telemetry")
    table = os.environ.get("BQ_TABLE", "telemetry_readings")
    table_id = f"{project}.{dataset}.{table}"

    client = get_bq_client()
    errors = client.insert_rows_json(table_id, [row])
    if errors:
        logger.error("BigQuery insert failed for %s: %s", table_id, errors)
        return jsonify({"error": "bigquery_insert_failed"}), 500

    return jsonify({"status": "ok", "recorded_at": row["recorded_at"]}), 200
