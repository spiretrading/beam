from datetime import timedelta
import unittest
import beam


class TestPeriodicSnapshotPublisher(unittest.TestCase):
  def test_snapshot_types(self):
    sequence = beam.SequencePublisher()
    sequence.push('A')
    periodic = beam.PeriodicSnapshotPublisher(lambda: 'A', beam.TriggerTimer())
    self.assertIsInstance(sequence, beam.SnapshotPublisher)
    self.assertIsInstance(periodic, beam.ObjectSnapshotPublisher)
    self.assertIsInstance(sequence, beam.Publisher)
    self.assertIsInstance(periodic, beam.Publisher)
    self.assertEqual(sequence.get_snapshot(), ['A'])
    updates = beam.Queue()
    self.assertEqual(sequence.snapshot_monitor(updates), ['A'])
    self.assertEqual(periodic.get_snapshot(), 'A')

  def test_refresh(self):
    environment = beam.tests.TimeServiceTestEnvironment()
    interval = timedelta(hours=1)
    values = iter([{'A'}, {'A'}, ValueError('Reload failed.'), {'B'}])

    def load():
      value = next(values)
      if isinstance(value, Exception):
        raise value
      return value

    publisher = beam.PeriodicSnapshotPublisher(
      load, beam.tests.TestTimer(interval, environment))
    updates = beam.Queue()
    self.assertEqual(publisher.snapshot_monitor(updates), {'A'})
    self.assertIsNone(updates.try_pop())
    for _ in range(2):
      environment.advance(interval)
      self.assertEqual(publisher.snapshot, {'A'})
      self.assertIsNone(updates.try_pop())
    environment.advance(interval)
    self.assertEqual(updates.try_pop(), {'B'})
    self.assertEqual(publisher.get_snapshot(), {'B'})
    subscriber = beam.Queue()
    publisher.monitor(subscriber)
    self.assertEqual(subscriber.try_pop(), {'B'})
    del publisher
    with self.assertRaises(beam.PipeBrokenException):
      updates.push('closed')

  def test_initial_load_failure(self):
    def load():
      raise ValueError('Initial load failed.')

    with self.assertRaisesRegex(ValueError, 'Initial load failed'):
      beam.PeriodicSnapshotPublisher(load, beam.TriggerTimer())


if __name__ == '__main__':
  unittest.main()
