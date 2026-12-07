import base64
import importlib.util
import json
import os
from decimal import Decimal
from pathlib import Path
import unittest
from unittest.mock import patch, MagicMock

path = Path(__file__).resolve().parents[2] / '02_cloud_aws/lambda_api/lambda_function.py'
with patch.dict(os.environ, {'IOT_DATA_ENDPOINT':'https://example.invalid'}), patch('boto3.resource'), patch('boto3.client'):
    spec = importlib.util.spec_from_file_location('api_under_test', path)
    api = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(api)

THING='psi3542-monitor-estufa'
GOOD={'temp_min':20,'temp_max':30,'humidity_min':40,'humidity_max':65}
OLD={'thingName':THING,'seq':Decimal(3),'temperature_c':Decimal(26),'humidity_pct':Decimal(69),'valid':True,'sample_uptime_ms':Decimal(100),'ingested_at_ms':Decimal(1796169405429),'ingested_at':'2026-12-01T23:56:45.429Z'}

def event(route, body=None):
    return {'routeKey':route,'pathParameters':{'thingName':THING},'body':body}

class Tests(unittest.TestCase):
    def setUp(self):
        api.table.reset_mock(); api.iot_data.reset_mock()
    def post(self, body):
        return api.lambda_handler(event('POST /devices/{thingName}/command',json.dumps(body)),None)
    def latest(self, item):
        api.table.query.return_value={'Items':[item] if item else []}
        return api.lambda_handler(event('GET /devices/{thingName}/telemetry/latest'),None)
    def test_valid(self):
        r=self.post(GOOD); self.assertEqual(r['statusCode'],202)
        self.assertIsNone(json.loads(r['body'])['applied'])
        kw=api.iot_data.publish.call_args.kwargs
        self.assertEqual(kw['topic'],f'psi3542/{THING}/command'); self.assertEqual(kw['qos'],1); self.assertFalse(kw['retain']); self.assertEqual(json.loads(kw['payload']),GOOD); self.assertLessEqual(len(kw['payload']),128)
    def test_rejections(self):
        for body in [{}, {'led':True}, dict(GOOD,temp_max=22), dict(GOOD,humidity_max=44), dict(GOOD,temp_min=-1), dict(GOOD,temp_max=51), dict(GOOD,humidity_max=101), dict(GOOD,humidity_min=-1),dict(GOOD,temp_min=True), dict(GOOD,temp_min=20.5),dict(GOOD,temp_min='20'),dict(GOOD,extra=1),dict(GOOD,temp_min=30), None, []]:
            with self.subTest(body=body): self.assertEqual(self.post(body)['statusCode'],400)
        api.iot_data.publish.assert_not_called()
    def test_duplicate(self):
        raw='{"temp_min":20,"temp_min":21,"temp_max":30,"humidity_min":40,"humidity_max":65}'
        self.assertEqual(api.post_command(THING,{'body':raw})['statusCode'],400); api.iot_data.publish.assert_not_called()
    def test_malformed(self):
        for raw in [None,'{','x'*2049]: self.assertEqual(api.post_command(THING,{'body':raw})['statusCode'],400)
    def test_base64(self):
        self.assertEqual(api.post_command(THING,{'body':base64.b64encode(json.dumps(GOOD).encode()).decode(),'isBase64Encoded':True})['statusCode'],202)
        self.assertEqual(api.post_command(THING,{'body':'!!!','isBase64Encoded':True})['statusCode'],400)
    def test_boundary(self):
        self.assertEqual(self.post({'temp_min':0,'temp_max':3,'humidity_min':95,'humidity_max':100})['statusCode'],202)
    def test_legacy(self):
        r=self.latest(OLD); self.assertEqual(r['statusCode'],200); self.assertNotIn('limits',json.loads(r['body']))
        self.assertEqual(api.table.query.call_args.kwargs['Limit'],1)
        self.assertFalse(api.table.query.call_args.kwargs['ScanIndexForward'])
    def test_climate(self):
        r=self.latest(dict(OLD, alarm_state='ACTIVE',buzzer_requested=True,causes={'humidity_high':True},limits={'humidity_max':Decimal(65),'temp_hysteresis':Decimal(1)},state_uptime_ms=Decimal(136),last_valid_uptime_ms=Decimal(100)))
        b=json.loads(r['body']); self.assertEqual(b['limits']['humidity_max'],65); self.assertTrue(b['causes']['humidity_high']); self.assertEqual(b['alarm_state'],'ACTIVE'); self.assertTrue(b['buzzer_requested'])
    def test_null(self):
        b=json.loads(self.latest(dict(OLD,temperature_c=None,humidity_pct=None,valid=False,last_valid_uptime_ms=None))['body']); self.assertIsNone(b['temperature_c']); self.assertIsNone(b['last_valid_uptime_ms']); self.assertFalse(b['valid'])
    def test_missing(self): self.assertEqual(self.latest(None)['statusCode'],404)
    def test_bad_route_or_thing(self):
        self.assertEqual(api.lambda_handler(event('GET /unknown'),None)['statusCode'],404)
        self.assertEqual(api.lambda_handler({'routeKey':'POST /devices/{thingName}/command','pathParameters':{'thingName':'psi3542-+'}},None)['statusCode'],400)
        api.iot_data.publish.assert_not_called()
    def test_failure_propagates(self):
        api.iot_data.publish.side_effect=RuntimeError('simulated error')
        try:
            with self.assertRaises(RuntimeError): self.post(GOOD)
        finally: api.iot_data.publish.side_effect=None

class HistoryTests(unittest.TestCase):
    route = 'GET /devices/{thingName}/telemetry/history'
    key1 = '1796169405429#0000000339#trace-1'
    key2 = '1796169402429#0000000338#trace-2'

    def setUp(self):
        api.table.reset_mock(return_value=True, side_effect=True)
        api.iot_data.reset_mock(return_value=True, side_effect=True)

    def history(self, params=None):
        e = event(self.route)
        if params is not None:
            e['queryStringParameters'] = params
        return api.lambda_handler(e, None)

    def test_default_and_order(self):
        api.table.query.return_value = {'Items': [dict(OLD, ingestionKey=self.key1), dict(OLD, ingestionKey=self.key2)]}
        r = self.history(); b = json.loads(r['body'])
        self.assertEqual(r['statusCode'], 200)
        self.assertEqual(b['count'], 2)
        self.assertEqual([x['ingestionKey'] for x in b['items']], [self.key1, self.key2])
        self.assertIsNone(b['next_cursor'])
        kw = api.table.query.call_args.kwargs
        self.assertEqual(kw['Limit'], 60)
        self.assertFalse(kw['ScanIndexForward'])
        self.assertTrue(kw['ConsistentRead'])
        self.assertEqual(kw['KeyConditionExpression'], api.Key('thingName').eq(THING))
        self.assertNotIn('ExclusiveStartKey', kw)
        api.table.scan.assert_not_called()
        api.iot_data.publish.assert_not_called()

    def test_cursor_two_pages(self):
        api.table.query.side_effect = [
            {'Items': [dict(OLD, ingestionKey=self.key1)], 'LastEvaluatedKey': {'thingName': THING, 'ingestionKey': self.key1}},
            {'Items': [dict(OLD, ingestionKey=self.key2)]},
        ]
        b = json.loads(self.history({'limit': '1'})['body'])
        self.assertEqual(b['next_cursor'], self.key1)
        c = json.loads(self.history({'limit': '1', 'cursor': b['next_cursor']})['body'])
        self.assertEqual(c['items'][0]['ingestionKey'], self.key2)
        self.assertIsNone(c['next_cursor'])
        self.assertEqual(api.table.query.call_args.kwargs['ExclusiveStartKey'], {'thingName': THING, 'ingestionKey': self.key1})
        self.assertEqual(api.table.query.call_args.kwargs['Limit'], 1)

    def test_empty(self):
        api.table.query.return_value = {'Items': []}
        self.assertEqual(json.loads(self.history()['body']), {'thingName': THING, 'items': [], 'count': 0, 'next_cursor': None})

    def test_old_new_null(self):
        new = dict(OLD, ingestionKey=self.key1, valid=False, temperature_c=None, humidity_pct=None, last_valid_uptime_ms=None, alarm_state='SILENCED', buzzer_requested=False, causes={'humidity_high':True}, limits={'humidity_max':Decimal(80)})
        api.table.query.return_value = {'Items': [new, dict(OLD, ingestionKey=self.key2)]}
        items = json.loads(self.history()['body'])['items']
        self.assertIsNone(items[0]['humidity_pct']); self.assertIsNone(items[0]['last_valid_uptime_ms'])
        self.assertFalse(items[0]['valid']); self.assertEqual(items[0]['limits']['humidity_max'],80)
        self.assertTrue(items[0]['causes']['humidity_high']); self.assertNotIn('limits',items[1])

    def test_limits(self):
        api.table.query.return_value = {'Items': []}
        for n in (1, 200):
            with self.subTest(n=n):
                self.assertEqual(self.history({'limit':str(n)})['statusCode'],200)
                self.assertEqual(api.table.query.call_args.kwargs['Limit'],n)

    def test_bad_parameters(self):
        for p in ({'limit':'0'}, {'limit':'201'}, {'limit':'-1'}, {'limit':'1.5'}, {'limit':'1,2'}, {'limit':True}, {'limit':' 2'}, {'cursor':''}, {'cursor':None}, {'cursor':'bad'}, {'cursor':self.key1+'x'*1024}, {'cursor':self.key1+'\n'}, {'unknown':'1'}, []):
            with self.subTest(p=p): self.assertEqual(self.history(p)['statusCode'],400)
        api.table.query.assert_not_called()

    def test_empty_last_key(self):
        api.table.query.return_value = {'Items': [], 'LastEvaluatedKey': {}}
        self.assertIsNone(json.loads(self.history()['body'])['next_cursor'])

    def test_partition_from_route(self):
        api.table.query.return_value = {'Items': []}
        e = event(self.route); e['pathParameters']['thingName'] = 'psi3542-other'
        e['queryStringParameters'] = {'cursor':self.key1}
        self.assertEqual(api.lambda_handler(e,None)['statusCode'],200)
        self.assertEqual(api.table.query.call_args.kwargs['ExclusiveStartKey']['thingName'],'psi3542-other')

    def test_database_error_propagates(self):
        api.table.query.side_effect = RuntimeError('simulated database error')
        with self.assertRaises(RuntimeError): self.history()


if __name__=='__main__': unittest.main()
