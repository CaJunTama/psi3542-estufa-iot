import os
from datetime import datetime, timezone
from decimal import Decimal, InvalidOperation

import boto3
from botocore.exceptions import ClientError

TABLE_NAME = os.environ.get("TABLE_NAME", "PSI3542Telemetry")
dynamodb = boto3.resource("dynamodb")
table = dynamodb.Table(TABLE_NAME)

CLIMATE_FIELDS = (
    "state_uptime_ms", "last_valid_uptime_ms", "alarm_state",
    "buzzer_requested", "causes", "limits",
)
CAUSE_FIELDS = ("temp_low", "temp_high", "humidity_low", "humidity_high")
LIMIT_FIELDS = (
    "temp_min", "temp_max", "humidity_min", "humidity_max",
    "temp_hysteresis", "humidity_hysteresis",
)


def _required(event, name):
    if name not in event:
        raise ValueError(f"missing field: {name}")
    return event[name]


def _integer_field(event, name, minimum=0):
    value = _required(event, name)
    if type(value) is not int or value < minimum:
        raise ValueError(f"invalid integer field: {name}")
    return value


def _boolean_field(event, name):
    value = _required(event, name)
    if type(value) is not bool:
        raise ValueError(f"invalid boolean field: {name}")
    return value


def _decimal_field(event, name):
    value = _required(event, name)
    if isinstance(value, bool) or not isinstance(value, (int, float, str, Decimal)):
        raise ValueError(f"invalid numeric field: {name}")
    try:
        result = Decimal(str(value))
    except (InvalidOperation, ValueError):
        raise ValueError(f"invalid numeric field: {name}") from None
    if not result.is_finite():
        raise ValueError(f"non-finite numeric field: {name}")
    return result


def _climate_fields(event, valid, sample_uptime_ms):
    # A11 legacy messages have none of the extended fields.
    # If any is present, require the entire P5 snapshot.
    if not any(name in event for name in CLIMATE_FIELDS):
        return {}
    state_uptime_ms = _integer_field(event, "state_uptime_ms")
    last_valid = _required(event, "last_valid_uptime_ms")
    if last_valid is not None:
        last_valid = _integer_field(event, "last_valid_uptime_ms")
    if state_uptime_ms < sample_uptime_ms:
        raise ValueError("state_uptime_ms precedes sample_uptime_ms")
    if last_valid is not None and last_valid > sample_uptime_ms:
        raise ValueError("last_valid_uptime_ms exceeds sample_uptime_ms")
    if valid and last_valid != sample_uptime_ms:
        raise ValueError("valid sample must match last_valid_uptime_ms")

    alarm_state = _required(event, "alarm_state")
    if alarm_state not in ("NORMAL", "ACTIVE", "SILENCED"):
        raise ValueError("invalid alarm_state")
    buzzer_requested = _boolean_field(event, "buzzer_requested")
    raw_causes = _required(event, "causes")
    raw_limits = _required(event, "limits")
    if not isinstance(raw_causes, dict) or not isinstance(raw_limits, dict):
        raise ValueError("causes and limits must be JSON objects")
    causes = {name: _boolean_field(raw_causes, name) for name in CAUSE_FIELDS}
    limits = {name: _decimal_field(raw_limits, name) for name in LIMIT_FIELDS}
    if buzzer_requested != (alarm_state == "ACTIVE"):
        raise ValueError("buzzer_requested inconsistent with alarm_state")
    if any(causes.values()) != (alarm_state != "NORMAL"):
        raise ValueError("causes inconsistent with alarm_state")
    if (causes["temp_low"] and causes["temp_high"]) or (
        causes["humidity_low"] and causes["humidity_high"]
    ):
        raise ValueError("contradictory alarm causes")

    # Same limit and hysteresis constraints as alarm_logic.c.
    if not limits["temp_min"] < limits["temp_max"]:
        raise ValueError("invalid temperature limits")
    if not Decimal(0) <= limits["humidity_min"] < limits["humidity_max"] <= Decimal(100):
        raise ValueError("invalid humidity limits")
    for prefix in ("temp", "humidity"):
        hyst = limits[f"{prefix}_hysteresis"]
        if hyst < 0 or 2 * hyst >= limits[f"{prefix}_max"] - limits[f"{prefix}_min"]:
            raise ValueError(f"invalid {prefix} hysteresis")

    return {
        "state_uptime_ms": state_uptime_ms,
        "last_valid_uptime_ms": last_valid,
        "alarm_state": alarm_state,
        "buzzer_requested": buzzer_requested,
        "causes": causes,
        "limits": limits,
    }


def lambda_handler(event, context):
    try:
        if not isinstance(event, dict):
            raise ValueError("event must be a JSON object")
        thing_name = _required(event, "thingName")
        device_id = _required(event, "device_id")
        if not isinstance(thing_name, str) or not thing_name.startswith("psi3542-"):
            raise ValueError("invalid thingName")
        if not isinstance(device_id, str) or device_id != thing_name:
            raise ValueError("device_id differs from thingName")
        seq = _integer_field(event, "seq")
        valid = _boolean_field(event, "valid")
        sample_uptime_ms = _integer_field(event, "sample_uptime_ms")
        ingested_at_ms = _integer_field(event, "ingested_at_ms", minimum=1)
        message_trace_id = _required(event, "message_trace_id")
        if not isinstance(message_trace_id, str) or not message_trace_id.strip():
            raise ValueError("invalid message_trace_id")

        climate = _climate_fields(event, valid, sample_uptime_ms)
        if climate and not valid:
            if (_required(event, "temperature_c") is not None or
                    _required(event, "humidity_pct") is not None):
                raise ValueError("invalid P5 sample must have null measurements")
            temperature_c = humidity_pct = None
        else:
            # Preserve numeric measurement requirements for legacy A11 messages.
            temperature_c = _decimal_field(event, "temperature_c")
            humidity_pct = _decimal_field(event, "humidity_pct")
            if not Decimal(0) <= humidity_pct <= Decimal(100):
                raise ValueError("humidity_pct outside 0..100")

        ingested_at = (
            datetime.fromtimestamp(ingested_at_ms / 1000.0, tz=timezone.utc)
            .isoformat(timespec="milliseconds")
            .replace("+00:00", "Z")
        )
    except (ValueError, TypeError, OverflowError, OSError, InvalidOperation) as exc:
        print(f"REJECTED malformed telemetry: {exc}")
        return {"status": "rejected", "reason": str(exc)}

    ingestion_key = f"{ingested_at_ms:013d}#{seq:010d}#{message_trace_id}"
    item = {
        "thingName": thing_name,
        "ingestionKey": ingestion_key,
        "message_trace_id": message_trace_id,
        "ingested_at_ms": ingested_at_ms,
        "ingested_at": ingested_at,
        "device_id": device_id,
        "seq": seq,
        "temperature_c": temperature_c,
        "humidity_pct": humidity_pct,
        "valid": valid,
        "sample_uptime_ms": sample_uptime_ms,
        **climate,
    }

    try:
        table.put_item(Item=item, ConditionExpression="attribute_not_exists(ingestionKey)")
    except ClientError as exc:
        code = exc.response["Error"]["Code"]
        if code == "ConditionalCheckFailedException":
            print(f"DUPLICATE ignored thingName={thing_name} seq={seq} trace={message_trace_id}")
            return {"status": "duplicate", "thingName": thing_name, "seq": seq}
        raise

    print(f"STORED thingName={thing_name} seq={seq} trace={message_trace_id} ingestionKey={ingestion_key}")
    return {"status": "stored", "thingName": thing_name, "seq": seq}
