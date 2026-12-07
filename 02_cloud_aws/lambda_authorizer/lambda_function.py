
import os
import hashlib
import hmac
import re

ALLOWED_THING = "psi3542-monitor-estufa"
ALLOWED_ROUTE = "POST /devices/{thingName}/command"


def lambda_handler(event, context):
    denied = {"isAuthorized": False}
    expected_hash = os.environ.get("TOKEN_SHA256", "")

    if not re.fullmatch(r"[0-9a-f]{64}", expected_hash):
        return denied

    if event.get("routeKey") != ALLOWED_ROUTE:
        return denied

    path = event.get("pathParameters") or {}

    if path.get("thingName") != ALLOWED_THING:
        return denied

    headers = {
        k.lower(): v
        for k, v in (event.get("headers") or {}).items()
    }

    authorization = headers.get("authorization", "")

    if not isinstance(authorization, str):
        return denied

    match = re.fullmatch(
        r"Bearer ([0-9a-f]{64})",
        authorization,
        flags=re.IGNORECASE
    )

    if not match:
        return denied

    received_hash = hashlib.sha256(
        match.group(1).encode("utf-8")
    ).hexdigest()

    return {
        "isAuthorized": hmac.compare_digest(
            received_hash, expected_hash
        )
    }
