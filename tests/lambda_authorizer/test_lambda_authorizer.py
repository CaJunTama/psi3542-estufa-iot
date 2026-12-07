"""Offline regression tests for the HTTP API Lambda authorizer."""
import hashlib
import importlib.util
import os
from pathlib import Path
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location(
    "estufa_authorizer", ROOT / "02_cloud_aws/lambda_authorizer/lambda_function.py"
)
mod = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mod)

# Synthetic fixtures only; never read or store deployed credentials.
TOKEN = "a" * 64
TOKEN_HASH = hashlib.sha256(TOKEN.encode("utf-8")).hexdigest()
ROUTE = "POST /devices/{thingName}/command"
THING = "psi3542-monitor-estufa"


class AuthorizerTests(unittest.TestCase):
    def check(self, event, expected, token_hash=TOKEN_HASH):
        with patch.dict(os.environ, {"TOKEN_SHA256": token_hash}, clear=True):
            self.assertEqual(mod.lambda_handler(event, None), {"isAuthorized": expected})

    def event(self, token=TOKEN, route=ROUTE, thing=THING):
        return {"routeKey": route, "pathParameters": {"thingName": thing},
                "headers": {"authorization": "Bearer " + token}}

    def test_valid(self):
        self.check(self.event(), True)

    def test_wrong_token(self):
        self.check(self.event("b" * 64), False)

    def test_missing_header(self):
        event = self.event()
        event.pop("headers")
        self.check(event, False)

    def test_malformed_header(self):
        for value in ("", TOKEN, "Basic " + TOKEN, "Bearer short", None, 123):
            with self.subTest(value=value):
                event = self.event()
                event["headers"]["authorization"] = value
                self.check(event, False)

    def test_other_device(self):
        self.check(self.event(thing="psi3542-other"), False)

    def test_other_route(self):
        self.check(self.event(route="GET /devices/{thingName}/telemetry/latest"), False)

    def test_invalid_configuration(self):
        for value in ("", "not-a-hash", "g" * 64):
            with self.subTest(value=value):
                self.check(self.event(), False, token_hash=value)

    def test_case_insensitive_header(self):
        event = self.event()
        event["headers"] = {"Authorization": "bearer " + TOKEN}
        self.check(event, True)


if __name__ == "__main__":
    unittest.main()
