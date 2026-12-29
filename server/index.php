<?php
// The leaderboards as a web page. Reads only: ?board=<all time number>&weekly=1&page=2
declare(strict_types=1);
require __DIR__ . '/lib/store.php';
header('Content-Type: text/html; charset=utf-8');
header("Content-Security-Policy: default-src 'none'; style-src 'unsafe-inline'; base-uri 'none'; form-action 'none'");
header('X-Content-Type-Options: nosniff');
header('Referrer-Policy: no-referrer');

const PER_PAGE = 50;

function h(string $text): string
{
    return htmlspecialchars($text, ENT_QUOTES | ENT_SUBSTITUTE, 'UTF-8');
}

function address(int $board, bool $weekly, int $page = 1): string
{
    return h('?board=' . $board . ($weekly ? '&weekly=1' : '') . ($page > 1 ? "&page=$page" : ''));
}

$config = require __DIR__ . '/config.php';
$get = static fn(string $key): string => is_string($_GET[$key] ?? null) ? $_GET[$key] : '';
$board = ctype_digit($get('board')) ? (int)$get('board') : $config['titles'][0][2];
$weekly = $get('weekly') === '1';
$page = ctype_digit($get('page')) ? max(1, min(100000, (int)$get('page'))) : 1;

$current = null;
$groups = [];
foreach ($config['titles'] as $title) {
    $groups[$title[0]][] = $title;
    if ($title[2] === $board) {
        $current = $title;
    }
}

$rows = [];
$total = 0;
$problem = '';
if ($current === null) {
    http_response_code(404);
    $problem = 'There is no such leaderboard.';
} else {
    try {
        $store = new Store($config);
        $number = $weekly ? $current[3] : $current[2];
        $rows = $store->top($number, ($page - 1) * PER_PAGE + 1, PER_PAGE, $_SERVER['REMOTE_ADDR'] ?? '');
        $total = $store->total($number);
    } catch (Fail $e) {
        http_response_code($e->getCode());
        $problem = $e->getCode() === 429 ? 'Too many requests. Try again in a minute.' : 'This leaderboard cannot be shown.';
    } catch (Throwable $e) {
        error_log('eden: ' . $e);
        http_response_code(500);
        $problem = 'The scores cannot be read right now.';
    }
}
$pages = max(1, (int)ceil($total / PER_PAGE));
$heading = $current ? ($current[0] === $current[1] ? $current[0] : "$current[0]: $current[1]") : 'Leaderboards';
?>
<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title><?= h($heading) ?> | Child of Eden Leaderboards</title>
<style>
:root { color-scheme: dark; --bg: #0b0d12; --panel: #141821; --line: #262c39; --text: #e8ebf2; --dim: #97a0b3; --hot: #7fd8ff; }
* { box-sizing: border-box; }
body { margin: 0; background: var(--bg); color: var(--text); font: 16px/1.5 system-ui, sans-serif; }
.wrap { max-width: 1040px; margin: 0 auto; padding: 32px 20px 48px; }
header { display: flex; align-items: center; gap: 16px; margin-bottom: 28px; }
header svg { flex: none; }
h1 { font-size: 1.5rem; line-height: 1.2; margin: 0; }
header p { margin: 2px 0 0; color: var(--dim); }
.cols { display: grid; grid-template-columns: 230px minmax(0, 1fr); gap: 32px; align-items: start; }
nav h3 { font-size: .85rem; font-weight: 600; color: var(--dim); margin: 0 0 4px; padding-left: 12px; }
nav ul { list-style: none; margin: 0 0 20px; padding: 0; }
nav a { display: block; padding: 7px 12px; border-radius: 6px; color: var(--text); text-decoration: none; }
a:hover { background: var(--panel); }
a:focus-visible { outline: 2px solid var(--hot); outline-offset: 2px; }
nav a[aria-current] { background: var(--panel); color: var(--hot); font-weight: 600; }
.top { display: flex; flex-wrap: wrap; justify-content: space-between; align-items: center; gap: 12px; margin-bottom: 14px; }
h2 { font-size: 1.25rem; margin: 0; }
.period { display: flex; border: 1px solid var(--line); border-radius: 8px; overflow: hidden; }
.period a { padding: 6px 14px; color: var(--dim); text-decoration: none; }
.period a[aria-current] { background: var(--hot); color: #06141c; font-weight: 600; }
table { width: 100%; border-collapse: collapse; }
th { text-align: left; font-size: .85rem; font-weight: 600; color: var(--dim); }
th, td { padding: 10px 12px; border-bottom: 1px solid var(--line); }
.rank { width: 4.5em; }
td.rank { color: var(--dim); }
.score { text-align: right; font-variant-numeric: tabular-nums; }
td.name { overflow-wrap: anywhere; }
tr.first td { font-size: 1.15rem; font-weight: 600; }
tr.first .score, tr.first .rank { color: var(--hot); }
.note { padding: 36px 12px; color: var(--dim); border-top: 1px solid var(--line); }
.pages { display: flex; justify-content: space-between; margin-top: 16px; color: var(--dim); }
.pages a { color: var(--text); padding: 4px 10px; border-radius: 6px; }
footer { margin-top: 40px; color: var(--dim); font-size: .85rem; }
@media (max-width: 720px) {
  .cols { grid-template-columns: minmax(0, 1fr); gap: 20px; }
  nav { display: grid; grid-template-columns: 1fr 1fr; gap: 0 12px; }
  nav ul { margin-bottom: 12px; }
  th, td { padding: 9px 6px; }
  .rank { width: 3.2em; }
}
</style>
</head>
<body>
<div class="wrap">
<header>
  <svg width="48" height="48" viewBox="0 0 48 48" fill="none" stroke="#7fd8ff" aria-hidden="true"><circle cx="24" cy="24" r="4" fill="#7fd8ff"/><circle cx="24" cy="24" r="11" stroke-width="3"/><circle cx="24" cy="24" r="17" stroke-width="2" opacity=".6"/><circle cx="24" cy="24" r="22.5" opacity=".3"/></svg>
  <div><h1>Child of Eden</h1><p>Leaderboards for the PS5 version</p></div>
</header>
<div class="cols">
<nav aria-label="Leaderboards">
<?php foreach ($groups as $group => $titles): ?>
  <div><h3><?= h($group) ?></h3><ul>
<?php foreach ($titles as $title): ?>
    <li><a href="<?= address($title[2], $weekly) ?>"<?= $title === $current ? ' aria-current="page"' : '' ?>><?= h($title[1]) ?></a></li>
<?php endforeach ?>
  </ul></div>
<?php endforeach ?>
</nav>
<main>
  <div class="top">
    <h2><?= h($heading) ?></h2>
<?php if ($current): ?>
    <div class="period">
      <a href="<?= address($board, false) ?>"<?= $weekly ? '' : ' aria-current="true"' ?>>All time</a>
      <a href="<?= address($board, true) ?>"<?= $weekly ? ' aria-current="true"' : '' ?>>This week</a>
    </div>
<?php endif ?>
  </div>
<?php if ($problem !== ''): ?>
  <p class="note"><?= h($problem) ?></p>
<?php elseif (!$rows): ?>
  <p class="note"><?= $total ? 'There are no more scores.' : ($weekly ? 'No scores yet this week. The board resets on Monday, 00:00 UTC.' : 'No scores yet. Yours could be the first.') ?></p>
<?php else: ?>
  <table>
    <thead><tr><th class="rank" scope="col">Rank</th><th scope="col">Player</th><th class="score" scope="col">Score</th></tr></thead>
    <tbody>
<?php foreach ($rows as $row): ?>
      <tr<?= $row['rank'] === 1 ? ' class="first"' : '' ?>><td class="rank"><?= $row['rank'] ?></td><td class="name"><?= h($row['name']) ?></td><td class="score"><?= number_format(Store::score($board, (int)$row['rating'])) ?></td></tr>
<?php endforeach ?>
    </tbody>
  </table>
<?php if ($pages > 1): ?>
  <div class="pages">
    <span><?php if ($page > 1): ?><a href="<?= address($board, $weekly, $page - 1) ?>">Previous</a><?php endif ?></span>
    <span>Page <?= $page ?> of <?= $pages ?></span>
    <span><?php if ($page < $pages): ?><a href="<?= address($board, $weekly, $page + 1) ?>">Next</a><?php endif ?></span>
  </div>
<?php endif ?>
<?php endif ?>
</main>
</div>
<footer>A fan project, not connected with the game's makers, Microsoft or Sony.</footer>
</div>
</body>
</html>
