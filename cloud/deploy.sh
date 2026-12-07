#!/usr/bin/env bash
set -euo pipefail

PROJECT_ID="${GCP_PROJECT:-furnace-controller}"
REGION="${GCP_REGION:-us-central1}"
DATASET="${BQ_DATASET:-furnace_telemetry}"
TABLE="${BQ_TABLE:-telemetry_readings}"
SECRET_NAME="${SECRET_NAME:-telemetry-api-key}"
FUNCTION_NAME="${FUNCTION_NAME:-telemetry-ingest}"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

if [[ -z "${ALLOWED_IP_CIDR:-}" ]]; then
  PUBLIC_IP="$(curl -s https://api.ipify.org)"
  PREFIX="$(echo "${PUBLIC_IP}" | awk -F. '{print $1"."$2"."$3".0/24"}')"
  ALLOWED_IP_CIDR="${PREFIX}"
fi

echo "Project       : ${PROJECT_ID}"
echo "Region        : ${REGION}"
echo "BigQuery      : ${PROJECT_ID}.${DATASET}.${TABLE}"
echo "Allowed CIDRs : ${ALLOWED_IP_CIDR}"

echo "Applying BigQuery schema..."
bq query --project_id="${PROJECT_ID}" --use_legacy_sql=false --label datacloud:antigravity < "${SCRIPT_DIR}/bigquery/schema.sql"

echo "Deploying Cloud Run function ${FUNCTION_NAME}..."
CLOUDSDK_METRICS_ENVIRONMENT="${CLOUDSDK_METRICS_ENVIRONMENT:+$CLOUDSDK_METRICS_ENVIRONMENT }datacloud.antigravity" \
  gcloud functions deploy "${FUNCTION_NAME}" \
  --gen2 \
  --project="${PROJECT_ID}" \
  --region="${REGION}" \
  --runtime=python312 \
  --source="${SCRIPT_DIR}/telemetry_ingest" \
  --entry-point=ingest_telemetry \
  --trigger-http \
  --allow-unauthenticated \
  --set-env-vars="ALLOWED_IP_CIDR=${ALLOWED_IP_CIDR},GCP_PROJECT=${PROJECT_ID},BQ_DATASET=${DATASET},BQ_TABLE=${TABLE}" \
  --set-secrets="TELEMETRY_API_KEY=${SECRET_NAME}:latest"

echo "Deployment complete."
