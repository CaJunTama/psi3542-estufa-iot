import copy
import unittest
from unittest.mock import patch, MagicMock
from decimal import Decimal
from boto3.dynamodb.types import TypeSerializer
from botocore.exceptions import ClientError

with patch('boto3.resource'):
    import lambda_function as mod

BASE = dict(thingName='psi3542-monitor-estufa', device_id='psi3542-monitor-estufa',
            seq=79, temperature_c=26.0, humidity_pct=71.0, valid=True,
            sample_uptime_ms=238155, ingested_at_ms=1796168278000,
            message_trace_id='local-test')
CLIMATE = dict(state_uptime_ms=238191, last_valid_uptime_ms=238155,
               alarm_state='NORMAL', buzzer_requested=False,
               causes=dict(temp_low=False,temp_high=False,humidity_low=False,humidity_high=False),
               limits=dict(temp_min=20.0,temp_max=30.0,humidity_min=40.0,humidity_max=80.0,
                           temp_hysteresis=1.0,humidity_hysteresis=2.0))

class IngestTests(unittest.TestCase):
    def setUp(self):
        mod.table = MagicMock()
        self.event = copy.deepcopy({**BASE, **CLIMATE})
    def stored(self, event):
        self.assertEqual(mod.lambda_handler(event,None)['status'],'stored')
        item = mod.table.put_item.call_args.kwargs['Item']
        TypeSerializer().serialize(item)
        self.assertEqual(mod.table.put_item.call_args.kwargs['ConditionExpression'], 'attribute_not_exists(ingestionKey)')
        return item
    def rejected(self, event):
        self.assertEqual(mod.lambda_handler(event,None)['status'],'rejected')
        mod.table.put_item.assert_not_called()
    def test_legacy(self):
        item=self.stored(BASE)
        self.assertNotIn('alarm_state',item)
        self.assertEqual(item['ingestionKey'],'1796168278000#0000000079#local-test')
    def test_legacy_invalid_numeric(self):
        self.stored({**BASE,'valid':False})
    def test_normal(self):
        item=self.stored(self.event)
        self.assertEqual(item['limits']['humidity_max'],Decimal('80.0'))
        self.assertEqual(item['causes'],CLIMATE['causes'])
    def test_active(self):
        self.event.update(alarm_state='ACTIVE',buzzer_requested=True,humidity_pct=82.0)
        self.event['causes']['humidity_high']=True
        self.stored(self.event)
    def test_silenced(self):
        self.event.update(alarm_state='SILENCED',humidity_pct=79.0)
        self.event['causes']['humidity_high']=True
        self.stored(self.event)
    def test_invalid_first(self):
        self.event.update(valid=False,temperature_c=None,humidity_pct=None,last_valid_uptime_ms=None)
        self.assertIsNone(self.stored(self.event)['temperature_c'])
    def test_invalid_after_valid(self):
        self.event.update(valid=False,temperature_c=None,humidity_pct=None,last_valid_uptime_ms=235155)
        self.assertEqual(self.stored(self.event)['last_valid_uptime_ms'],235155)
    def test_invalid_with_alarm(self):
        self.event.update(valid=False,temperature_c=None,humidity_pct=None,last_valid_uptime_ms=235155,alarm_state='ACTIVE',buzzer_requested=True)
        self.event['causes']['humidity_high']=True
        self.stored(self.event)
    def test_partial(self):
        del self.event['limits']; self.rejected(self.event)
    def test_mismatch(self):
        self.event['device_id']='psi3542-other'; self.rejected(self.event)
    def test_buzzer_mismatch(self):
        self.event['buzzer_requested']=True; self.rejected(self.event)
    def test_cause_mismatch(self):
        self.event['causes']['humidity_high']=True; self.rejected(self.event)
    def test_bad_humidity(self):
        self.event['humidity_pct']=101; self.rejected(self.event)
    def test_bad_hysteresis(self):
        self.event['limits']['temp_hysteresis']=5; self.rejected(self.event)
    def test_bad_timestamp(self):
        self.event['last_valid_uptime_ms']=1; self.rejected(self.event)
    def test_bad_bool(self):
        self.event['valid']=1; self.rejected(self.event)
    def test_null_valid(self):
        self.event['temperature_c']=None; self.rejected(self.event)
    def test_invalid_numeric_p5(self):
        self.event['valid']=False; self.rejected(self.event)
    def test_nonfinite(self):
        self.event['temperature_c']=float('nan'); self.rejected(self.event)
    def test_duplicate(self):
        mod.table.put_item.side_effect=ClientError({'Error':{'Code':'ConditionalCheckFailedException'}},'PutItem')
        self.assertEqual(mod.lambda_handler(self.event,None)['status'],'duplicate')
    def test_other_aws_error(self):
        mod.table.put_item.side_effect=ClientError({'Error':{'Code':'AccessDeniedException'}},'PutItem')
        with self.assertRaises(ClientError): mod.lambda_handler(self.event,None)

if __name__=='__main__': unittest.main()
