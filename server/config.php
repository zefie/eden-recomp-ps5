<?php
// Child of Eden leaderboards: settings. Do not change them here: put your own into config.local.php, which wins over
// this file. See config.local.example.php.
$config = [
    // SQLite file. Best kept outside the web folder, e.g. '/var/lib/eden/scores.sqlite'.
    'database' => __DIR__ . '/data/scores.sqlite',
    // The game's boards for a controller: group, name, all time number, weekly number (resets on Monday 00:00 UTC).
    // It has others for Kinect, which this version leaves out.
    'titles' => [
        ['Matrix', 'Normal', 11, 12], ['Matrix', 'Hard', 22, 41],
        ['Evolution', 'Normal', 25, 44], ['Evolution', 'Hard', 26, 45],
        ['Beauty', 'Normal', 29, 48], ['Beauty', 'Hard', 30, 53],
        ['Passion', 'Normal', 33, 52], ['Passion', 'Hard', 34, 49],
        ['Journey', 'Normal', 37, 56], ['Journey', 'Hard', 38, 57],
        ['Hope', 'Hope', 62, 64],
    ],
    // Scores above this wait for `php admin.php approve`. A guess: the game's own achievements ask for 800,000. Change it
    // as real scores come in.
    'review_above' => ['default' => 5000000],
    'registrations_per_hour' => 5,     // for one address
    'submits_per_minute' => 20,        // for one player
    'reads_per_minute' => 240,         // for one address
];
return is_file(__DIR__ . '/config.local.php') ? array_replace($config, require __DIR__ . '/config.local.php') : $config;
