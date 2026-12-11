import argparse
from contextlib import closing

import pymysql
import yaml

BASE_VERSION = 1


def connect(config_path):
  with open(config_path, encoding='utf-8') as file:
    config = yaml.safe_load(file)['data_store']
  host, port = config['address'].rsplit(':', 1)
  return pymysql.connect(host=host, port=int(port),
    user=str(config['username']), password=str(config['password']),
    database=str(config['schema']), charset='utf8mb4')


def load_version(cursor, data_store):
  cursor.execute('SELECT 1 FROM information_schema.tables WHERE '
    'table_schema = DATABASE() AND table_name = %s', ('data_store_version',))
  if cursor.fetchone() is None:
    return None
  cursor.execute('SELECT version FROM data_store_version WHERE data_store = %s',
    (data_store,))
  row = cursor.fetchone()
  return None if row is None else row[0]


def initialize_version(cursor, data_store, version):
  cursor.execute('CREATE TABLE IF NOT EXISTS data_store_version ('
    'data_store VARCHAR(64) NOT NULL PRIMARY KEY, version INT NOT NULL)')
  cursor.execute(
    'INSERT INTO data_store_version (data_store, version) VALUES (%s, %s)',
    (data_store, version))


def migrate(data_store, steps):
  parser = argparse.ArgumentParser(
    description='v1.0 Copyright (C) 2026 Spire Trading Inc.')
  parser.add_argument('-c', '--config', type=str, help='Configuration file.',
    default='config.yml')
  parser.add_argument('--check', action='store_true',
    help='List the pending steps without running them.')
  args = parser.parse_args()
  with closing(connect(args.config)) as connection:
    with connection.cursor() as cursor:
      version = load_version(cursor, data_store)
      if version is None:
        if not args.check:
          initialize_version(cursor, data_store, BASE_VERSION + len(steps))
          connection.commit()
        return
      pending = list(enumerate(steps, BASE_VERSION + 1))[
        max(version - BASE_VERSION, 0):]
      for step_version, step in pending:
        if args.check:
          print('%s %d: %s' % (data_store, step_version, step.__name__))
        else:
          step(cursor)
          cursor.execute(
            'UPDATE data_store_version SET version = %s WHERE data_store = %s',
            (step_version, data_store))
          connection.commit()
