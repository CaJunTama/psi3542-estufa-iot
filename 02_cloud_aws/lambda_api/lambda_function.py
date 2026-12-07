import base64
import json
import os
import re
from decimal import Decimal

import boto3
from boto3.dynamodb.conditions import Key


TABLE_NAME = os.environ.get("TABLE_NAME", "PSI3542Telemetry")
IOT_DATA_ENDPOINT = os.environ["IOT_DATA_ENDPOINT"]


dynamodb = boto3.resource("dynamodb")
table = dynamodb.Table(TABLE_NAME)

iot_data = boto3.client(
    "iot-data",
    endpoint_url=IOT_DATA_ENDPOINT,
)


def response(status_code, body):
    return {
        "statusCode": status_code,
        "headers": {"content-type": "application/json"},
        "body": json.dumps(body),
    }


def plain_number(value):
    if isinstance(value, Decimal):
        if value == value.to_integral_value():
            return int(value)
        return float(value)
    if isinstance(value, dict):
        return {key: plain_number(val) for key, val in value.items()}
    if isinstance(value, list):
        return [plain_number(val) for val in value]
    return value


def validate_thing_name(value):
    if not isinstance(value, str) or not value.startswith("psi3542-"):
        return False
    allowed = set(
        "abcdefghijklmnopqrstuvwxyz"
        "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
        "0123456789-_"
    )
    return bool(value) and all(c in allowed for c in value)


def get_latest(thing_name):
    result = table.query(
        KeyConditionExpression=Key("thingName").eq(thing_name),
        ScanIndexForward=False,
        Limit=1,
        ConsistentRead=True,
    )
    items = result.get("Items", [])
    if not items:
        return response(
            404,
            {"error": "telemetry_not_found", "thingName": thing_name},
        )

    item = items[0]
    return response(200, telemetry_item(item))


TELEMETRY_FIELDS = (
    "thingName", "seq", "temperature_c", "humidity_pct", "valid",
    "sample_uptime_ms", "ingested_at_ms", "ingested_at",
    "state_uptime_ms", "last_valid_uptime_ms", "alarm_state",
    "buzzer_requested", "causes", "limits",
)



def telemetry_item(item, include_key=False):
    # Old records lack additional climate attributes. Do not invent them.
    fields = TELEMETRY_FIELDS + (("ingestionKey",) if include_key else ())
    return {key: plain_number(item[key]) for key in fields if key in item}


HISTORY_DEFAULT_LIMIT = 60
HISTORY_MAX_LIMIT = 200


def parse_history_params(event):
    params = event.get("queryStringParameters")
    if params is None:
        params = {}
    if not isinstance(params, dict) or set(params) - {"limit", "cursor"}:
        raise ValueError("unknown history parameter")
    limit = params.get("limit", str(HISTORY_DEFAULT_LIMIT))
    if not isinstance(limit, str) or not re.fullmatch(r"[0-9]{1,3}", limit):
        raise ValueError("limit must be an integer from 1 to 200")
    limit = int(limit)
    if not 1 <= limit <= HISTORY_MAX_LIMIT:
        raise ValueError("limit outside 1..200")
    cursor = params.get("cursor")
    if "cursor" in params:
        # The cursor is the existing sort key, not a credential or access token.
        # Partition is always derived from the validated route, not the cursor.
        if (not isinstance(cursor, str) or len(cursor.encode("utf-8")) > 1024
                or not re.fullmatch(r"[0-9]{13,}#[0-9]{10,}#[^\x00-\x1f\x7f]+", cursor)):
            raise ValueError("invalid cursor")
    return limit, cursor


def get_history(thing_name, event):
    try:
        limit, cursor = parse_history_params(event)
    except (ValueError, TypeError, UnicodeError) as exc:
        return response(400, {"error": "invalid_history_parameters", "reason": str(exc)})

    query_args = {
        "KeyConditionExpression": Key("thingName").eq(thing_name),
        "ScanIndexForward": False,
        "Limit": limit,
        "ConsistentRead": True,
    }
    if cursor is not None:
        query_args["ExclusiveStartKey"] = {
            "thingName": thing_name, "ingestionKey": cursor,
        }
    result = table.query(**query_args)
    items = [telemetry_item(item, include_key=True) for item in result.get("Items", [])]
    last_key = result.get("LastEvaluatedKey") or {}
    return response(200, {
        "thingName": thing_name,
        "items": items,
        "count": len(items),
        "next_cursor": last_key.get("ingestionKey"),
    })


LIMIT_FIELDS = {"temp_min", "temp_max", "humidity_min", "humidity_max"}


def unique_object(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError("duplicate field")
        result[key] = value
    return result


def parse_json_body(event):
    raw = event.get("body")
    if not isinstance(raw, str) or len(raw) > 2048:
        raise ValueError("invalid body")
    if event.get("isBase64Encoded", False):
        raw = base64.b64decode(raw, validate=True).decode("utf-8")
    return json.loads(raw, object_pairs_hook=unique_object)


def validate_limits(body):
    if not isinstance(body, dict) or set(body) != LIMIT_FIELDS:
        return False
    if any(type(value) is not int for value in body.values()):
        return False
    return (
        0 <= body["temp_min"] < body["temp_max"] <= 50
        and 0 <= body["humidity_min"] < body["humidity_max"] <= 100
        and body["temp_max"] - body["temp_min"] >= 3
        and body["humidity_max"] - body["humidity_min"] >= 5
    )


def post_command(thing_name, event):
    try:
        body = parse_json_body(event)
    except (ValueError, TypeError, UnicodeError, RecursionError):
        return response(400, {"error": "invalid_json"})

    if not validate_limits(body):
        return response(400, {
            "error": "invalid_command",
            "expected": {"temp_min": 20, "temp_max": 30,
                         "humidity_min": 40, "humidity_max": 80},
            "constraints": {"temperature_range": [0, 50],
                            "humidity_range": [0, 100],
                            "min_temperature_span": 3,
                            "min_humidity_span": 5,
                            "integer_values": True},
        })

    payload = json.dumps(body, separators=(",", ":"), sort_keys=True).encode("utf-8")
    topic = f"psi3542/{thing_name}/command"
    iot_data.publish(topic=topic, qos=1, retain=False, payload=payload)
    print(f"COMMAND_ACCEPTED thingName={thing_name} topic={topic}")
    # Accepted by IoT Data Plane, NOT confirmation from the ESP32.
    return response(202, {"accepted": True, "thingName": thing_name,
                          "command": body, "applied": None})


def lambda_handler(event, context):
    route_key = event.get("routeKey", "")
    path_parameters = event.get("pathParameters") or {}
    thing_name = path_parameters.get("thingName")

    if not validate_thing_name(thing_name):
        return response(400, {"error": "invalid_thing_name"})

    if route_key == "GET /devices/{thingName}/telemetry/latest":
        return get_latest(thing_name)

    if route_key == "GET /devices/{thingName}/telemetry/history":
        return get_history(thing_name, event)

    if route_key == "POST /devices/{thingName}/command":
        return post_command(thing_name, event)

    return response(404, {"error": "route_not_found"})
