# Receiving problems and ideas

`server.py` takes what people send with the form on the public page, without an account. It needs only the Python of Debian and gives nothing back: reports are read over SSH.
Every report is a folder in `/var/lib/phausis-feedback` with `report.json` and up to 5 files.

- Only the public page may send, one file has at most 200 MB, all together 20 GB, and 5 GB of the disk always stay free.
- 5 reports an hour from one address and 200 a day in all. The address itself is never stored: a salted hash stays in memory for at most an hour or two.
- After 30 days a report is deleted.
- The service has a user of its own, sees no home folders and can write only its own folder.

## Installing

As root on the server, with this folder copied to it:

    install -D -m 644 server.py /opt/phausis-feedback/server.py
    install -m 644 phausis-feedback.service /etc/systemd/system/
    systemctl daemon-reload
    systemctl enable --now phausis-feedback

In the DNS, the name needs an A record for the server, and an AAAA record if it has IPv6. Add to the `Caddyfile`, check it with `caddy validate`, and reload Caddy:

    feedback.example.org {
        request_body {
            max_size 201MiB
        }
        reverse_proxy 127.0.0.1:8377
    }

For a mail about each new report, write `/etc/phausis-feedback.env` with the rights 600: `FEEDBACK_MAIL_HOST`, `FEEDBACK_MAIL_FROM`, `FEEDBACK_MAIL_TO`,
`FEEDBACK_MAIL_PASSWORD`, and `FEEDBACK_MAIL_USER` when it is not the sender. The mail has only the name of the folder.

Keep access logs of this name off in Caddy, which is the case unless `log` is set for it.

The page gets the form when it is made with the address of the server and one for questions about the data:

    FEEDBACK_SERVER=https://feedback.example.org FEEDBACK_CONTACT=name@example.org python3 tools/public_page/make.py FOLDER

Try once on the server: the sixth report within an hour is refused, also with a made-up `X-Forwarded-For`. A large file with a wrong `X-Report` gives an answer, not a network error.
After a broken upload, `journalctl -u caddy | grep remote_ip` shows whether Caddy writes addresses into its error log. If so, limit how long the journal is kept.

## Personal data

The form asks for no name or address. Still, a photo can show people, raw files can hold the place, the owner's name and the number of the camera, and an IP address is needed for
the connection. So the answer to "do you process personal data" is yes, but little: the contract for data processing with the provider of the server is needed.

## Reading

    rsync -a server:/var/lib/phausis-feedback/ reports/

This needs root on the server, with `--rsync-path='sudo rsync'` when root cannot log in. The files come from strangers: open photos only with Phausis or another program that is up to date, and never run anything from a ZIP file.
When someone asks to have a report deleted, the last six characters of the folder are its number. Delete the folder on the server and in every copy.

Tests: `python3 test_server.py`
