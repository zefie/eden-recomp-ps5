# Leaderboard server for Child of Eden

`api.php` takes scores and gives rankings. `index.php` is a web page that shows them. It works beside the E4 server, in a
folder and with a database of its own. There is no relay and no port to open.

## What you need

- A web server with **HTTPS** and a certificate that browsers accept. The game takes nothing else, and does not follow
  redirects.
- **PHP 7.4 or newer** with SQLite: `sudo apt install php-sqlite3 php-cli` on Debian and Ubuntu.

## Setting it up

1. Copy this folder to your web space, for example as `eden/`, with its hidden `.htaccess` files.
2. Let PHP write to `data/`: `sudo chown www-data data` (or whichever user runs PHP).
3. Open `https://your.server/eden/api.php?do=top&board=11`. It should say `ok` and then `0`.

If it says `PHP has no pdo_sqlite`, install `php-sqlite3` and restart the web server or PHP-FPM. If it says `PHP cannot
write to the data folder`, do step 2 again. For `error server`, look for `eden:` in the web server's error log.

**Check that these are refused**: `config.php`, `admin.php`, `lib/store.php` and `data/`. Apache does that with the
`.htaccess` files, when `AllowOverride` lets them. nginx ignores them, so give it this before the block that runs PHP:

```nginx
location ~ ^/eden/(data|lib)/ { deny all; }
location ~ ^/eden/((config.*|admin)\.php|README\.md|test\.sh)$ { deny all; }
```

The database holds the players' keys, so on nginx move it out of the web folder as well: copy
`config.local.example.php` to `config.local.php` and set `database`.

## The game

Copy `.env.example` in the main folder to `.env`, fill in the address and build the app. An app that is already built
can use another server with a line `server=https://your.server/eden/api.php` in `userdata/args.txt`. `online=0` turns
the leaderboards off.

## Looking after it

`php admin.php` on the server, as the user that owns `data/`:

| | |
|---|---|
| `players` | who has registered |
| `held` | scores that wait, because they are very high (`review_above` in `config.php`) |
| `approve <player>`, `reject <player>` | decide about them |
| `trust <player>`, `untrust <player>` | their scores never wait |
| `ban <player>`, `unban <player>` | hides them and refuses their scores |
| `delete-score <board> <player>`, `delete-player <player>` | removes them |
| `move-player <old> <new>` | name and scores, for someone who lost their key |

Scores come from the player's own console, so a determined cheater can send a believable one. Results made with the test
menu's help are not sent. The database has names, keys and scores, so treat it as personal data.

`./test.sh` checks everything in throwaway Docker containers.
