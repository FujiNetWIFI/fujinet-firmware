# clients.lib.sh -- sourced by a cart's rigs, which run console clients built in
# fujinet-dbc-clients. FUJINET_CLIENTS is its checkout, default beside this one. Sets CLIENTS to
# the cart's directory there and exports FW, this checkout, for that directory's build.sh.
#
#   . ../common/scripts/clients.lib.sh <cart>

FW=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)
export FW
CLIENTS=${FUJINET_CLIENTS:-$(dirname "$FW")/fujinet-dbc-clients}/$1
if [ ! -x "$CLIENTS/build.sh" ]; then
    echo "$(basename "$0"): no $CLIENTS/build.sh; set FUJINET_CLIENTS" >&2
    exit 1
fi

# client_image NAME EXT -- a client's image: config from this cart's build/, where fujinet-config's
# make install puts it, else NAME from CLIENTS, built there first when it is missing. Run from the
# cart's directory.
client_image() {
    if [ "$1" = config ]; then
        [ -f "build/config.$2" ] || { echo "no build/config.$2; make install in fujinet-config" >&2; return 1; }
        echo "$PWD/build/config.$2"
        return
    fi
    [ -f "$CLIENTS/build/$1.$2" ] || (cd "$CLIENTS" && ./build.sh "$1") >&2 || return 1
    [ -f "$CLIENTS/build/$1.$2" ] || { echo "no $CLIENTS/build/$1.$2" >&2; return 1; }
    echo "$CLIENTS/build/$1.$2"
}
