import argparse
from contextlib import closing

import pymysql
import yaml

BASE_VERSION = 1


def connect(config):
  host, port = config['address'].rsplit(':', 1)
  return pymysql.connect(host=host, port=int(port),
    user=str(config['username']), password=str(config['password']),
    database=str(config['schema']), charset='utf8mb4')


def load_version(cursor, data_store):
  cursor.execute('SELECT 1 FROM information_schema.tables WHERE '
    'table_schema = DATABASE() AND table_name = %s', ('data_store_version',))
  if cursor.fetchone() is None:
    return False, None
  cursor.execute('SELECT version FROM data_store_version WHERE data_store = %s',
    (data_store,))
  row = cursor.fetchone()
  return True, None if row is None else row[0]


def initialize_version(cursor, data_store, version):
  cursor.execute('CREATE TABLE IF NOT EXISTS data_store_version ('
    'data_store VARCHAR(64) NOT NULL PRIMARY KEY, version INT NOT NULL)')
  cursor.execute(
    'INSERT INTO data_store_version (data_store, version) VALUES (%s, %s)',
    (data_store, version))


def preview_version(data_store, has_table, version, target, pending):
  current = 'Uninitialized' if version is None else version
  print(f'  Current version: {current}')
  print(f'  Target version: {target}\n')
  if version is None:
    if not has_table:
      print('  Would create table data_store_version')
    print(f'  Would initialize {data_store} to version {target}')
    print('  Would commit transaction')
    return
  if not pending:
    print('No migrations required.')
    return
  for step_version, step in pending:
    print(f'  Would apply migration {step_version}: {step.__name__}')
    print(f'  Would update data store version to {step_version}')
    print('  Would commit transaction')
  count = len(pending)
  noun = 'migration' if count == 1 else 'migrations'
  print(f'\n{count} {noun} would be applied.')


def migrate(data_store, steps):
  parser = argparse.ArgumentParser(
    description='v1.0 Copyright (C) 2026 Spire Trading Inc.')
  parser.add_argument('-c', '--config', type=str, help='Configuration file.',
    default='config.yml')
  parser.add_argument('--check', action='store_true',
    help='List the pending steps without running them.')
  parser.add_argument('--dry-run', action='store_true',
    help='Preview all migration operations without changing the database.')
  args = parser.parse_args()
  if args.dry_run:
    print(f'[DRY RUN] Migrating {data_store}\n')
    print(f'  Configuration: {args.config}')
  try:
    with open(args.config, encoding='utf-8') as file:
      config = yaml.safe_load(file)['data_store']
    if args.dry_run:
      print(f"  Database: {config['address']}")
      print(f"  Schema: {config['schema']}")
    connection = connect(config)
  except pymysql.MySQLError:
    if args.dry_run:
      raise SystemExit('Error: Unable to connect to database.') from None
    raise
  except (OSError, yaml.YAMLError, KeyError, ValueError, TypeError,
      AttributeError):
    if args.dry_run:
      raise SystemExit('Error: Unable to load data store configuration.') \
        from None
    raise
  with closing(connection):
    with connection.cursor() as cursor:
      has_table, version = load_version(cursor, data_store)
      target = BASE_VERSION + len(steps)
      pending = []
      if version is not None:
        pending = list(enumerate(steps, BASE_VERSION + 1))[
          max(version - BASE_VERSION, 0):]
      if args.dry_run:
        preview_version(data_store, has_table, version, target, pending)
        return
      if version is None:
        if not args.check:
          initialize_version(cursor, data_store, target)
          connection.commit()
        return
      for step_version, step in pending:
        if args.check:
          print('%s %d: %s' % (data_store, step_version, step.__name__))
        else:
          step(cursor)
          cursor.execute(
            'UPDATE data_store_version SET version = %s WHERE data_store = %s',
            (step_version, data_store))
          connection.commit()
