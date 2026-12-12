{
    sub(/\r$/, "")
    if (NF == 0) next
    if (NF != 2 || $1 !~ /^package:[A-Za-z0-9_.]+$/ || $2 !~ /^uid:[0-9]+$/) {
        invalid = 1
        next
    }
    uid = substr($2, 5) + 0
    if (uid > 2147483647) {
        invalid = 1
        next
    }
    appid = uid % 100000
    if (appid >= 10000 && appid <= 19999 && !seen[appid]++) {
        ids = ids (count ? "," : "") sprintf("%d", appid)
        ++count
    }
}
END {
    if (invalid || count == 0 || count > 1024) exit 1
    print ids
}
