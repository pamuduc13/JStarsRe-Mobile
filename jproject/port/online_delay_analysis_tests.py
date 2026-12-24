"""Synthetic clock fixtures for honest, bounded latency reports."""
import json,tempfile,unittest
from pathlib import Path
from analyze_online_delay import analyze

class DelayAnalysisTests(unittest.TestCase):
    def trace(self,body,overwritten=0):
        path=Path(self.directory.name)/'trace.csv'
        path.write_text(f'# overwritten={overwritten}\nevent,steady_us,thread,id,value,detail\n'+body)
        return path
    def setUp(self):self.directory=tempfile.TemporaryDirectory()
    def tearDown(self):self.directory.cleanup()
    def test_local_pairing_and_units(self):
        report=analyze(self.trace('frame_prepare_begin,1000,1,7,0,0\nflip_enqueue,2000,1,7,2,0\nflip_dequeue,4000,2,7,2000,1\npresent_call_begin,6000,2,7,0,0\nnative_publish_begin,7000,3,100,9,1\nnative_publish_end,8000,3,100,10,1\n'))
        self.assertEqual(report['metrics']['flip_queue_age_ms']['p50'],2)
        self.assertEqual(report['metrics']['prepare_start_to_present_call_ms']['p50'],5)
        self.assertEqual(report['metrics']['native_publisher_cpu_ms']['p50'],1)
        self.assertEqual(report['event_counts']['native_publications_advanced'],1)
        self.assertNotIn('input_latency_ms',report['metrics'])
    def test_truncation_does_not_invent_pair(self):
        report=analyze(self.trace('present_call_begin,6000,1,7,0,0\n',37))
        self.assertNotIn('prepare_start_to_present_call_ms',report['metrics'])
        self.assertEqual(report['unpaired_events']['frame_to_present'],1)
        self.assertEqual(report['overwritten_events'],37)
    def test_counter_and_worker_are_not_frame_identity(self):
        report=analyze(self.trace('native_publish_begin,1000,1,100,9,1\nnative_publish_end,2000,2,100,10,1\nnative_cache_index,3000,1,2,9,0\n'))
        self.assertNotIn('native_publisher_cpu_ms',report['metrics'])
        self.assertNotIn('network_input_delay_ms',report['metrics'])
    def test_window_and_missing_durations(self):
        report=analyze(self.trace('flip_dequeue,1000,1,7,-1,0\nudp_transport_lock,2000,1,0,200,8\n'),1500,3000)
        self.assertEqual(report['metrics']['socket_read_to_transport_lock_ms']['p50'],.2)
        self.assertNotIn('flip_queue_age_ms',report['metrics'])
    def test_rejects_partial_or_unknown_schema(self):
        with self.assertRaises(ValueError):analyze(self.trace('native_packet_network,1000,1,7,0\n'))
        path=Path(self.directory.name)/'bad.csv';path.write_text('event,time\na,1\n')
        with self.assertRaises(ValueError):analyze(path)

if __name__=='__main__':unittest.main()
