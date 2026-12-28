import importlib.util
from pathlib import Path
import sys

if any(len(arg) > 2 and '--dry-run'.startswith(arg) for arg in sys.argv[1:]):
  sys.dont_write_bytecode = True

directory = Path(__file__).resolve().parent
helper_name = 'data_store_migration_utils.py'
helper_path = directory / helper_name
if not helper_path.is_file():
  helper_path = directory / '..' / '..' / 'Python' / helper_name
  if not helper_path.is_file():
    helper_path = directory / '..' / 'Python' / helper_name
spec = importlib.util.spec_from_file_location(
  'data_store_migration_utils', helper_path)
data_store_migration_utils = importlib.util.module_from_spec(spec)
spec.loader.exec_module(data_store_migration_utils)


def main():
  data_store_migration_utils.migrate('ServiceLocatorDataStore', [])


if __name__ == '__main__':
  main()
