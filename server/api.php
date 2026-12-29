<?php
// The game's interface. Answers are plain text: "ok" or "error <reason>" on the first line, then
// tab separated rows. The player's key travels in the X-Eden-Key header, never in the address.
//   POST do=register name              -> ok, id, key
//   POST do=rename name                -> ok
//   POST do=submit board rating cols   -> ok, rank (0: held for a look)
//   GET  do=top board from count       -> ok, total, then rank id rating name cols
//   GET  do=around board count         -> the same, with the player in the middle
declare(strict_types=1);
require __DIR__ . '/lib/store.php';
header('Content-Type: text/plain; charset=utf-8');
header('Cache-Control: no-store');
header('X-Content-Type-Options: nosniff');

function text(string $key): string
{
    $value = $_POST[$key] ?? $_GET[$key] ?? '';
    if (!is_string($value)) {
        throw new Fail("bad $key", 422);
    }
    return $value;
}

function number(string $key, ?int $default = null): int
{
    $value = text($key);
    if ($value === '' && $default !== null) {
        return $default;
    }
    $result = filter_var($value, FILTER_VALIDATE_INT);
    if ($result === false) {
        throw new Fail("bad $key", 422);
    }
    return $result;
}

try {
    $config = require __DIR__ . '/config.php';
    $store = new Store($config);
    $do = text('do');
    if (in_array($do, ['register', 'rename', 'submit'], true) && $_SERVER['REQUEST_METHOD'] !== 'POST') {
        throw new Fail('use POST', 405);
    }
    $key = $_SERVER['HTTP_X_EDEN_KEY'] ?? '';
    $address = $_SERVER['REMOTE_ADDR'] ?? '';
    switch ($do) {
        case 'register':
            [$id, $token] = $store->register(text('name'), $address);
            echo "ok\n$id\t$token\n";
            break;
        case 'rename':
            $store->rename($key, text('name'));
            echo "ok\n";
            break;
        case 'submit':
            echo "ok\n" . $store->submit($key, number('board'), number('rating'), text('cols')) . "\n";
            break;
        case 'top':
        case 'around':
            $board = number('board');
            $rows = $do === 'top' ? $store->top($board, number('from', 1), number('count', 20), $address)
                : $store->around($key, $board, number('count', 20), $address);
            echo "ok\n" . $store->total($board) . "\n";
            foreach ($rows as $row) {
                echo "{$row['rank']}\t{$row['id']}\t{$row['rating']}\t{$row['name']}\t{$row['columns']}\n";
            }
            break;
        default:
            throw new Fail('unknown request', 400);
    }
} catch (Fail $e) {
    http_response_code($e->getCode());
    echo "error {$e->getMessage()}\n";
} catch (Throwable $e) {
    error_log('eden: ' . $e);
    http_response_code(500);
    // The two usual causes, so that they can be told apart without the log
    if (!extension_loaded('pdo_sqlite')) {
        echo "error server: PHP has no pdo_sqlite\n";
    } elseif (!is_writable(__DIR__ . '/data')) {
        echo "error server: PHP cannot write to the data folder\n";
    } else {
        echo "error server\n";
    }
}
