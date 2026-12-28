import argparse
import importlib.util
import os
from pathlib import Path
import sys

if any(len(arg) > 2 and '--dry-run'.startswith(arg) for arg in sys.argv[1:]):
  sys.dont_write_bytecode = True

directory = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location('setup_utils',
  directory / 'Python' / 'setup_utils.py')
setup_utils = importlib.util.module_from_spec(spec)
spec.loader.exec_module(setup_utils)


def make_sub_args(arg_vars, *args):
  sub_args = []
  for arg in args:
    if arg_vars[arg] is not None:
      sub_args.append('--' + arg + '=' + arg_vars[arg])
  return sub_args


def setup_application(application, arg_vars, *args):
  root_path = os.getcwd()
  try:
    os.chdir(os.path.join(application, 'Application'))
    arguments = make_sub_args(arg_vars, *args)
    if arg_vars['dry_run']:
      arguments.append('--dry-run')
    return setup_utils.run_subscript('setup.py', arguments)
  finally:
    os.chdir(root_path)


def setup_server(server, arg_vars):
  setup_application(server, arg_vars, 'local', 'world', 'address', 'password')


def setup_server_with_mysql(server, arg_vars):
  return setup_application(server, arg_vars, 'local', 'world', 'address',
    'password', 'public_key', 'mysql_address', 'mysql_username',
    'mysql_password', 'mysql_schema')


def setup_service_locator(arg_vars):
  if arg_vars['mysql_password'] is None:
    arg_vars = arg_vars.copy()
    arg_vars['mysql_password'] = arg_vars['password']
  return setup_application('ServiceLocator', arg_vars, 'local', 'world',
    'private_key', 'mysql_address', 'mysql_username', 'mysql_password',
    'mysql_schema')


def main():
  parser = argparse.ArgumentParser(
    description='v1.0 Copyright (C) 2020 Spire Trading Inc.')
  parser.add_argument('-l', '--local', type=str, help='Local interface.',
    required=False)
  parser.add_argument('-w', '--world', type=str, help='Global interface.',
    required=False)
  parser.add_argument('-a', '--address', type=str, help='Spire address.',
    required=False)
  parser.add_argument('--public_key', type=str,
    help='ServiceLocator public key PEM file.', required=True)
  parser.add_argument('--private_key', type=str,
    help='ServiceLocator private key PEM file.', required=True)
  parser.add_argument('-p', '--password', type=str, help='Password.',
    required=False)
  parser.add_argument('-ma', '--mysql_address', type=str, help='MySQL address.',
    required=False)
  parser.add_argument('-mu', '--mysql_username', type=str,
    help='MySQL username.', required=False)
  parser.add_argument('-mp', '--mysql_password', type=str,
    help='MySQL password.', required=False)
  parser.add_argument('-ms', '--mysql_schema', type=str, help='MySQL schema.',
    required=False)
  parser.add_argument('--dry-run', action='store_true',
    help='Preview the configuration without writing files.')
  arg_vars = vars(parser.parse_args())
  arg_vars['public_key'] = str(Path(arg_vars['public_key']).resolve())
  arg_vars['private_key'] = str(Path(arg_vars['private_key']).resolve())
  admin_client_arg_vars = arg_vars.copy()
  if admin_client_arg_vars['address'] is None and arg_vars['local'] is not None:
    admin_client_arg_vars['address'] = arg_vars['local'] + ':20000'
  admin_client_arg_vars['username'] = 'root'
  admin_client_arg_vars['password'] = ''
  overwrites = [
    setup_application('AdminClient', admin_client_arg_vars, 'address',
      'username', 'password', 'public_key'),
    setup_application('ClientTemplate', arg_vars, 'local'),
    setup_application('HttpFileServer', arg_vars, 'local', 'world'),
    setup_service_locator(arg_vars),
    setup_application('ServletTemplate', arg_vars, 'local'),
    setup_server_with_mysql('UidServer', arg_vars),
    setup_application('WebSocketEchoServer', arg_vars, 'local', 'world')]
  if arg_vars['dry_run']:
    created = overwrites.count(False)
    overwritten = overwrites.count(True)
    created_files = 'file' if created == 1 else 'files'
    overwritten_files = 'file' if overwritten == 1 else 'files'
    print(f'{created} {created_files} would be created, '
      f'{overwritten} {overwritten_files} would be overwritten.')


if __name__ == '__main__':
  main()
