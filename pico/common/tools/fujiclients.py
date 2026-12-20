"""fujiclients.py -- where a cart's rigs get the console clients they run: the cart's directory
in a fujinet-dbc-clients checkout (FUJINET_CLIENTS, default beside this repo), whose build.sh
builds them against this checkout. The shell rigs' counterpart is scripts/clients.lib.sh.
"""

import os
import subprocess

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", ".."))


def directory(cart):
    base = os.environ.get("FUJINET_CLIENTS",
                          os.path.join(os.path.dirname(ROOT), "fujinet-dbc-clients"))
    return os.path.join(base, cart)


def build(cart, *clients, env=None):
    """Runs the cart's build.sh for the clients and returns its build directory."""
    where = directory(cart)
    subprocess.run([os.path.join(where, "build.sh"), *clients], cwd=where, check=True,
                   env=dict(env if env is not None else os.environ, FW=ROOT),
                   stdout=subprocess.DEVNULL)
    return os.path.join(where, "build")
