from concurrent.futures import Future, wait
from contextvars import ContextVar, copy_context
from datetime import datetime, timedelta
import threading
import unittest
import weakref
import beam


def during_apply(publisher, operation):
  context = copy_context()
  started = threading.Event()
  result = Future()

  def run():
    started.set()
    try:
      result.set_result(operation())
    except BaseException as error:
      result.set_exception(error)

  def hold():
    threading.Thread(target=context.run, args=(run,), daemon=True).start()
    if not started.wait(5):
      raise TimeoutError('Publisher operation did not start.')
    if wait([result], timeout=0.01).done:
      result.result()
      raise AssertionError('Publisher operation completed during apply.')

  publisher.apply(hold)
  return result.result(timeout=5)


class TestPeriodicSnapshotPublisher(unittest.TestCase):
  def test_queue_writer_publisher_during_apply(self):
    source = beam.QueueWriterPublisher()
    sequence = beam.SequencePublisher()
    queue = beam.Queue()
    source.monitor(sequence)
    source.monitor(queue)
    self.assertEqual(during_apply(source, lambda: len(source)), 2)
    value = object()
    during_apply(source, lambda: source.push(value))
    self.assertIs(sequence.snapshot[0], value)
    self.assertIs(queue.try_pop(), value)

  def test_sequence_during_apply(self):
    sequence = beam.SequencePublisher()
    during_apply(sequence, lambda: sequence.push('A'))
    self.assertEqual(during_apply(sequence, lambda: sequence.snapshot), ['A'])
    updates = beam.Queue()
    snapshot = during_apply(
      sequence, lambda: sequence.snapshot_monitor(updates))
    self.assertEqual(snapshot, ['A'])
    self.assertIsNone(updates.try_pop())
    subscriber = beam.Queue()
    during_apply(sequence, lambda: sequence.monitor(subscriber))
    self.assertEqual(subscriber.try_pop(), 'A')
    sequence.push('B')
    self.assertEqual(updates.try_pop(), 'B')
    self.assertEqual(subscriber.try_pop(), 'B')

  def test_reactor_during_apply(self):
    publisher = beam.PeriodicSnapshotPublisher(lambda: 'A', beam.TriggerTimer())
    reactor = during_apply(publisher, lambda: beam.monitor(publisher))
    self.assertIsNotNone(reactor)

  def test_subscription_during_apply(self):
    timer = beam.TriggerTimer()
    value = ContextVar('value')
    token = value.set('A')
    try:
      publisher = during_apply(timer.get_publisher(),
        lambda: beam.PeriodicSnapshotPublisher(value.get, timer))
      self.assertEqual(publisher.snapshot, 'A')
    finally:
      value.reset(token)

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
    environment = beam.tests.TimeServiceTestEnvironment(datetime(2026, 1, 1))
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

  def test_unread_snapshot_lifetime(self):
    class Value:
      pass

    publisher = beam.PeriodicSnapshotPublisher(Value, beam.TriggerTimer())
    queue = beam.Queue()
    publisher.monitor(queue)
    snapshot = weakref.ref(publisher.snapshot)
    del publisher
    self.assertIsNotNone(snapshot())
    del queue
    self.assertIsNone(snapshot())

  def test_non_comparable_snapshot(self):
    class Unsupported:
      __eq__ = None

    class Ambiguous:
      def __eq__(self, other):
        return self

      def __bool__(self):
        raise ValueError('Ambiguous truth value.')

    environment = beam.tests.TimeServiceTestEnvironment(datetime(2026, 1, 1))
    interval = timedelta(hours=1)
    first = Unsupported()
    values = [first, first, Ambiguous(), Ambiguous()]
    publisher = beam.PeriodicSnapshotPublisher(
      iter(values).__next__, beam.tests.TestTimer(interval, environment))
    try:
      updates = beam.Queue()
      self.assertIs(publisher.snapshot_monitor(updates), first)
      for value in values[1:]:
        environment.advance(interval)
        self.assertIs(updates.try_pop(), value)
        self.assertIs(publisher.snapshot, value)
    finally:
      del publisher

  def test_initial_load_failure(self):
    def load():
      raise ValueError('Initial load failed.')

    with self.assertRaises(ValueError):
      beam.PeriodicSnapshotPublisher(load, beam.TriggerTimer())


if __name__ == '__main__':
  unittest.main()
