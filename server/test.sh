#!/bin/bash
# Runs the server in throwaway PHP containers and checks it. Needs Docker. Touches nothing outside a temporary folder.
D=$(cd "$(dirname "$0")" && pwd); T=$(mktemp -d); N=edentest$$; bad=0
trap 'docker rm -f $N >/dev/null 2>&1; docker run --rm -v "$T:/t" php:8.3-apache rm -rf /t/www; rm -rf "$T"' EXIT
mkdir $T/www; cp -r $D/{index.php,api.php,admin.php,config.php,lib,data,.htaccess} $T/www/; rm -f $T/www/data/*.sqlite*; echo "<?php return ['submits_per_minute' => 30];" > $T/www/config.local.php; chmod -R a+rwX $T/www
for f in index.php api.php admin.php config.php lib/store.php; do docker run --rm -v "$D:/s:ro" php:7.4-cli php -l /s/$f | grep -q '^No syntax' || { echo "FAIL 7.4 syntax $f"; bad=1; }; done
docker run -d --name $N -p 127.0.0.1::80 -v "$T/www:/var/www/html" php:8.3-apache sh -c "sed -i 's/AllowOverride None/AllowOverride All/' /etc/apache2/apache2.conf; exec apache2-foreground" >/dev/null
U=http://127.0.0.1:$(docker port $N 80 | head -1 | sed 's/.*://'); for i in $(seq 40); do curl -s $U/api.php >/dev/null && break; sleep .25; done
is() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1: got [$2] want [$3]"; bad=1; fi; }
api() { curl -s "$@" $U/api.php; }; line() { sed -n "$1p"; }
# key board score purified time items [rating]
sub() { r=${7:-$((($3<<37)|($4<<30)|($6<<23)|(8388607-$5)))}; api -H "X-Eden-Key: $1" -d do=submit -d board=$2 -d rating=$r --data-urlencode "cols=1:i:$4,2:i:$5,3:i:$6,4:i:$3"; }
A=$(api -d do=register -d name=Alice | line 2 | cut -f2); B=$(api -d do=register -d 'name=Bob 2' | line 2 | cut -f2)
is 'key length' ${#A} 64
is 'name taken, any case' "$(api -d do=register -d name=ALICE)" 'error name taken'
is 'bad name' "$(api -d do=register --data-urlencode 'name=<b>x' | cut -c1-11)" 'error name:'
is 'first score' "$(sub $A 11 1000 50 400000 3 | line 2)" 1
is 'better score' "$(sub $B 11 812345 97 380000 12 | line 2)" 1
is 'worse score keeps best' "$(sub $B 11 10 1 400000 0 >/dev/null; api -G -d do=top -d board=11 | tail -n +2 | cut -f1,2,4,5 | tr '\t\n' ' ;')" '2;1 2 Bob 2 1:i:97,2:i:380000,3:i:12,4:i:812345;2 1 Alice 1:i:50,2:i:400000,3:i:3,4:i:1000;'
is 'same score, better purified wins' "$(sub $A 22 500 50 400000 3 >/dev/null; sub $B 22 500 60 400000 3 | line 2)" 1
is 'around' "$(api -G -H "X-Eden-Key: $A" -d do=around -d board=11 -d count=1 | line 3 | cut -f4)" Alice
is 'around, no score' "$(api -G -H "X-Eden-Key: $A" -d do=around -d board=25 | wc -l)" 2
is 'unknown key' "$(sub $(printf '0%.0s' {1..64}) 11 1 1 1 1)" 'error unknown player'
is 'rating does not match' "$(sub $A 11 1000 50 400000 3 77)" 'error columns do not fit the score'
is 'more than 100 % purified' "$(sub $A 11 1000 101 400000 3)" 'error columns do not fit the score'
is 'no time' "$(sub $A 11 1000 50 0 3)" 'error columns do not fit the board'
is 'missing columns' "$(api -H "X-Eden-Key: $A" -d do=submit -d board=11 -d rating=5 -d cols=4:i:5)" 'error columns do not fit the board'
is 'bad columns' "$(api -H "X-Eden-Key: $A" -d do=submit -d board=11 -d rating=5 --data-urlencode "cols=1:i:5';--")" 'error bad columns'
is 'Kinect board' "$(sub $A 23 1000 50 400000 3)" 'error unknown board'
is 'Hope' "$(api -H "X-Eden-Key: $A" -d do=submit -d board=62 -d rating=7777 -d cols=1:i:4000 | line 2)" 1
is 'very high score is held' "$(sub $A 25 9000000 50 400000 3 | line 2)" 0
is 'held is not shown' "$(api -G -d do=top -d board=25 | wc -l)" 2
is 'held is listed' "$(docker exec -u www-data $N php admin.php held | grep -c '9,000,000')" 1
is 'approved' "$(docker exec -u www-data $N php admin.php approve 1)" '1 approved'
is 'register by GET' "$(curl -s "$U/api.php?do=register&name=Eve")" 'error use POST'
is 'multiplayer is not there' "$(api -d do=relay)" 'error unknown request'
for p in config.php config.local.php admin.php lib/store.php data/scores.sqlite data/; do is "hidden $p" "$(curl -s -o /dev/null -w '%{http_code}' $U/$p)" 403; done
is 'page score' "$(curl -s "$U/?board=11" | grep -oE 'class="score">[^<]+' | cut -d'>' -f2 | tr '\n' ' ')" '812,345 1,000 '
is 'page Hope' "$(curl -s "$U/?board=62" | grep -oE '<h2>[^<]+|class="score">[^<]+' | cut -d'>' -f2 | tr '\n' ' ')" 'Hope 7,777 '
is 'page unknown board' "$(curl -s -o /dev/null -w '%{http_code}' "$U/?board=99")" 404
is 'page hostile input' "$(curl -s "$U/?board=%3Cscript%3E&page=%22%3E%3Cscript%3E" | grep -c '<script')" 0
is 'every board opens' "$(for b in 11 22 25 26 29 30 33 34 37 38 62; do for w in '' '&weekly=1'; do curl -s -o /dev/null -w '%{http_code}\n' "$U/?board=$b$w"; done; done | grep -c 200)" 22
is 'ban hides' "$(docker exec -u www-data $N php admin.php ban 2 >/dev/null; api -G -d do=top -d board=11 | tail -n +2 | cut -f1,4 | tr '\t\n' ' ;')" '1;1 Alice;'
is 'errors in the log' "$(docker logs $N 2>&1 | grep -cE 'PHP (Warning|Notice|Deprecated|Fatal|Parse)|eden: ')" 0
[ $bad = 0 ] && echo "all good" || echo "something failed"; exit $bad
