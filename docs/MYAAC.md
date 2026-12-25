# MyAAC and Database Setup

[Documentation index](README.md) | [Build guide](BUILD.md) | [Login Server setup](LOGIN_SERVER.md)

These instructions describe database preparation and MyAAC integration. For how the database relates to houses, depots and worlds, start with the [server administration tutorial](SERVER_TUTORIAL.md).

## Contents

- [Database schema and clean installation](#database-schema)
- [Configure MyAAC](#configure-myaac)
  - [MyAAC compatibility with the current configuration](#myaac-compatibility-with-the-current-configuration)
- [Existing installations](#existing-installations)
- [Multiworld and MyAAC](#multiworld-and-myaac)

## Database schema

The current server schema is located at:

```text
schemas/mysql.sql
```

**This is a clean-install schema, not an upgrade script:** it contains `DROP TABLE` statements and can destroy existing data. Stop all server processes and back up the database before maintenance. Never import it into an existing installation; compare schemas and plan individual migrations instead.

First create a new, empty database and a database user with the necessary permissions using your MySQL or MariaDB administration tool. From PowerShell in the repository root, start the database client, replacing the placeholders with your own user and new database name:

```powershell
mariadb -u <username> -p <new_database_name>
```

Do not type the angle brackets. The client prompts for the database user's password. At the `MariaDB` or `mysql` prompt, type:

```sql
source schemas/mysql.sql;
```

This imports the server tables into the selected **new empty database**. Type `exit` to leave the client. If the installed client is named `mysql` rather than `mariadb`, use that command name instead.

Before importing, confirm in your database administration tool that the selected database is the new, empty one and that the user can create its tables and other schema objects. Read any client errors rather than assuming the import succeeded. At the database prompt, you can inspect the resulting table names and reserved account identities without displaying passwords:

```sql
SHOW TABLES;
SELECT id, name FROM accounts WHERE id = 1 OR name = '10';
```

For a successful clean import, the query should show account ID/name `1` and account name `10`. If the result is different, stop and investigate the import or selected database before starting the server; do not overwrite records blindly. Database privileges required later depend on the operations enabled, including startup schema checks and any maintenance features.

The clean schema already seeds account `1` and its Account Manager character, plus the reserved account named `10` for the Cast list. Cast does not need a separate sample character. Do not import this schema again to add those records to an existing database; inspect the existing accounts and their dependencies after a verified backup and obtain authorization before making changes.

On Linux, from a Bash terminal in the repository root, an alternative for a **new empty database** is:

```bash
mariadb -u username -p database_name < schemas/mysql.sql
```

Replace the example user and database name before running the Linux command as well. Keep database passwords out of shared screenshots, logs and documentation.

## Configure MyAAC

MyAAC must connect to the same database used by the OTX server. Configure MyAAC with the same:

- MariaDB/MySQL host.
- Port.
- Username.
- Password.
- Database name.

The server uses these values in `config.lua`. This is an example, not a set of credentials to copy unchanged:

```lua
sqlHost = "127.0.0.1"
sqlPort = 3306
sqlUser = "otx_user"
sqlPass = "<your-password>"
sqlDatabase = "otxserver2"
```

Configure MyAAC to use the exact same database and preserve the tables and columns defined by `schemas/mysql.sql`. Do not replace the server schema with a schema from another distribution without checking compatibility.

Replace the example host, port, user, password and database name with the values for your installation, using a dedicated database account with the permissions it needs. Keep `config.lua` private and do not post its real connection values. After saving, start a test server from the repository root and read the connection log; a compiled executable alone does not confirm that database access works. Configure MyAAC separately with the matching connection, then test login and character creation with a test account.

### MyAAC compatibility with the current configuration

Some MyAAC installations expect `sqlType` to detect the database settings, but this server uses MySQL without that obsolete setting. In MyAAC's `system/database.php`, the existing TFS 0.3 detection can also check for `sqlHost` and default the database type to `mysql` when `sqlType` is absent:

```php
if (isset($config['lua']['sqlType']) || isset($config['lua']['sqlHost'])) {
	// Keep the existing branches; in the TFS 0.3 branch use:
	$config['database_type'] = $config['lua']['sqlType'] ?? 'mysql';
}
```

Keep the existing host, user, password, database and encryption assignments. In the `$ots->connect` parameters, pass the configured port as `'port' => $config['database_port'] ?? 3306`. Do not hardcode credentials into the site.

In affected versions, `system/functions.php` also needs to trim the value after removing an inline Lua comment. Otherwise a boolean such as `false -- explanation` can cause an HTTP 500 during configuration loading:

```php
$value = trim(preg_replace('/--.*$/i', '', $value));
```

These are changes to the separate MyAAC installation, not files included with this server. Back up the affected MyAAC files before editing, and reapply or integrate the changes after a MyAAC update if necessary. Check PHP syntax and the web-server error log; PHP opcode caching can delay the changes until the cache is refreshed or the web server is restarted.

If an older theme reports an invalid security token when opening account actions, check its POST forms. Each form must include MyAAC's `{{ csrf() }}` in Twig, or `<?php csrf(); ?>` in a PHP template. Do not disable CSRF protection. Clear the affected compiled Twig template through MyAAC's cache controls after editing and reload the account page before submitting a form. Reapply theme fixes after updating the theme if necessary.

## Existing installations

For an existing installation:

1. Stop the Login Server and all worlds.
2. Back up MariaDB/MySQL.
3. Compare the current schema with `schemas/mysql.sql`.
4. Apply only the migrations that are required.
5. Configure MyAAC with the same database connection.
6. Start the Login Server and worlds according to [LOGIN_SERVER.md](LOGIN_SERVER.md).
7. Test login, the character list, and character creation.

Do not run destructive migrations without a backup.

## Multiworld and MyAAC

The server world selection is defined in `data/XML/servers.xml`. MyAAC must use a database and account configuration compatible with the server, while world processes and ports belong to the OTX server.

World data includes:

- `world_id` to distinguish worlds.
- Account and character names and data.
- Ports defined in `data/XML/servers.xml` for the Login Server and each world.

See [LOGIN_SERVER.md](LOGIN_SERVER.md) to start the processes on Windows, Linux, or WSL.
