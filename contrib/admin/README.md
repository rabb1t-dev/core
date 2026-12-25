# Admin panel

A small LAN-only web front end for running the server: accounts, characters, bans, realms, a GM
console, and the two config files. Live actions go out as GM commands over the loopback SOAP
port; listings are read straight from the database, with credentials parsed out of
`mangosd.conf` so there is one place that holds them.

It can create accounts and restart the server. **Do not expose it to the internet.** Bind it to
loopback and put a TLS-terminating reverse proxy in front if other machines on your LAN need it.

## Running it

```bash
cd contrib/admin
python3 -m venv venv && ./venv/bin/pip install -r requirements.txt

# Password hash for the panel login; the plaintext is never stored.
./venv/bin/python -c "from werkzeug.security import generate_password_hash as g; import getpass; print(g(getpass.getpass()))"

export VMA_ADMIN_USER=admin
export VMA_ADMIN_HASH='<the hash printed above>'
export VMA_SECRET=$(python3 -c "import secrets; print(secrets.token_hex(32))")
export VMA_SOAP_USER=<a GM account> VMA_SOAP_PASSWORD=<its password>
export VMA_BIND=127.0.0.1 VMA_PORT=8099
./venv/bin/python app.py
```

Keep these in an env file readable only by the server user (`chmod 600`) and point a systemd unit
at it with `EnvironmentFile=` if you want it to run as a service.

## Settings

| Variable | Default | Meaning |
|---|---|---|
| `VMA_ADMIN_USER` | `admin` | Panel login name |
| `VMA_ADMIN_HASH` | none | Werkzeug password hash for that login; required |
| `VMA_SECRET` | random per start | Session signing key; set it or every restart logs you out |
| `VMA_SOAP_URL` | `http://127.0.0.1:7878/` | The world server's SOAP endpoint |
| `VMA_SOAP_USER`, `VMA_SOAP_PASSWORD` | none | GM account used for console commands |
| `VMA_MANGOSD_CONF`, `VMA_REALMD_CONF` | `~/server/etc/*.conf` | Config files; database credentials come from here |
| `VMA_BIND`, `VMA_PORT` | `0.0.0.0`, `8099` | Listen address; use `127.0.0.1` behind a proxy |
| `VMA_BEHIND_PROXY` | unset | `1` when a TLS proxy is in front: Secure cookies, HSTS, trust `X-Forwarded-*` |
| `VMA_CERT_HOST` | unset | Hostname on the proxy's certificate; enables the expiry warning |
| `VMA_HARNESS_PATTERN` | `^(HARNESS\|PANEL\|STRESS\|BOT\|RAIDGUILD)` | Account names listed as bots rather than people |

`smoke.sh` requests every page and `sectest.sh` checks auth, CSRF and the login throttle; both
read `VMA_USER` and `VMA_PASS` from the environment; `sectest.sh` also needs `VMA_TEST_ACCOUNT`, an existing game account its account actions are aimed at.
