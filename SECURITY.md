# Security Policy

## Supported Versions

| Version | Supported          |
| ------- | ------------------ |
| 2.0.x   | :white_check_mark: |
| 1.0.x   | :x: (upgrade to 2.0.0) |

## Reporting a Vulnerability

Please do not open public issues for security vulnerabilities, especially those
that could expose personal parish or catechumen data.

Report vulnerabilities by email to **diocesis.hispaniarum7@gmail.com** with:

- A description of the issue and its impact.
- Steps to reproduce (or a proof of concept that does not contain real personal data).
- The application version and operating system affected.

You can expect an initial response within 7 days. Once fixed, the issue will be
documented in `CHANGELOG.md` and a new release tag will be published.

## Data handling notes

Catholic Formation stores all parish data locally in a per-user SQLite database
(see `README.md`, section *Datos y base de datos*). It does not transmit data to
external servers. Keep regular backups of `catequesi.db` (using Excel export or
copying the file while the application is closed).
