<?php
// Moderation, from the server's command line only:
//   php admin.php players | ban <id> | unban <id> | delete-score <board> <id> | delete-player <id>
//   php admin.php move-player <old id> <new id>     name and scores, for someone who lost their key
//   php admin.php held | approve <id> | reject <id> | trust <id> | untrust <id>
declare(strict_types=1);
if (PHP_SAPI !== 'cli') {
    http_response_code(404);
    exit;
}
require __DIR__ . '/lib/store.php';
$store = new Store(require __DIR__ . '/config.php');
$a = array_slice($argv, 1) + ['', '', ''];
switch ($a[0]) {
    case 'players':
        foreach ($store->players() as $p) {
            printf("%d\t%s\t%d boards\t%s%s\n", $p['id'], $p['name'], $p['boards'], gmdate('Y-m-d', (int)$p['created']), $p['banned'] ? "\tbanned" : '');
        }
        break;
    case 'held':
        foreach ($store->held() as $h) {
            printf("player %d\t%s\tboard %d\t%s\t%s\t%s\n", $h['player'], $h['name'], $h['board'], number_format(Store::score((int)$h['board'], (int)$h['rating'])),
                gmdate('Y-m-d H:i', (int)$h['achieved']), $h['why']);
        }
        break;
    case 'approve': echo $store->approve((int)$a[1]), " approved\n"; break;
    case 'reject': echo $store->reject((int)$a[1]), " rejected\n"; break;
    case 'trust': echo $store->setTrusted((int)$a[1], true) ? "trusted\n" : "no such player\n"; break;
    case 'untrust': echo $store->setTrusted((int)$a[1], false) ? "no longer trusted\n" : "no such player\n"; break;
    case 'move-player':
        try {
            printf("player %d is %s now, with the scores of player %d\n", $a[2], $store->movePlayer((int)$a[1], (int)$a[2]), $a[1]);
        } catch (Fail $e) {
            echo $e->getMessage(), "\n";
            exit(1);
        }
        break;
    case 'ban': echo $store->setBanned((int)$a[1], true) ? "banned\n" : "no such player\n"; break;
    case 'unban': echo $store->setBanned((int)$a[1], false) ? "unbanned\n" : "no such player\n"; break;
    case 'delete-score': echo $store->deleteScore((int)$a[1], (int)$a[2]), " deleted\n"; break;
    case 'delete-player': echo $store->deletePlayer((int)$a[1]) ? "deleted\n" : "no such player\n"; break;
    default: echo "players | ban <id> | unban <id> | delete-score <board> <id> | delete-player <id>\nmove-player <old id> <new id>\nheld | approve <id> | reject <id> | trust <id> | untrust <id>\n"; exit(1);
}
