"""Provisioning requires explicit local settings and never inspects installed firmware."""
import sys
import unittest
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'scripts'))
from device import configuration

class ConfigurationTests(unittest.TestCase):
    def values(self):
        return {'OPENAI_API_KEY':'sk-test-not-a-real-key','WIFI_SSID':'Test network','WIFI_PASSWORD':'test-password'}
    def test_explicit_configuration(self):
        result=configuration(self.values())
        self.assertEqual(result['ssid'],'Test network')
        self.assertEqual(result['model'],'gpt-realtime')
    def test_every_required_field_is_required(self):
        for name in self.values():
            values=self.values();del values[name]
            with self.subTest(name=name),self.assertRaisesRegex(RuntimeError,name): configuration(values)
    def test_open_network(self):
        values=self.values();values['WIFI_PASSWORD']=''
        self.assertEqual(configuration(values)['password'],'')
    def test_ssid_limit_counts_bytes(self):
        values=self.values();values['WIFI_SSID']='界'*11
        with self.assertRaisesRegex(RuntimeError,'WIFI_SSID'): configuration(values)
    def test_invalid_model_cannot_enter_url(self):
        values=self.values();values['OPENAI_MODEL']='gpt-realtime?bad=value'
        with self.assertRaisesRegex(RuntimeError,'OPENAI_MODEL'): configuration(values)
    def test_invalid_wifi_password(self):
        for password in ['short','g'*64,'a'*65]:
            values=self.values();values['WIFI_PASSWORD']=password
            with self.subTest(length=len(password)),self.assertRaisesRegex(RuntimeError,'WIFI_PASSWORD'): configuration(values)
    def test_hex_wifi_key(self):
        values=self.values();values['WIFI_PASSWORD']='a1'*32
        self.assertEqual(configuration(values)['password'],'a1'*32)
    def test_unknown_field_names_do_not_supply_wifi(self):
        values={'OPENAI_API_KEY':'sk-test-not-a-real-key','ssid':'Test network','password':'test-password'}
        with self.assertRaisesRegex(RuntimeError,'WIFI_SSID'): configuration(values)
