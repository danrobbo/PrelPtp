# Notes for Claude

## Line endings

This is a Windows-only project. Every text file you create or edit must use CRLF (`\r\n`) line endings, never bare LF.

- After writing a file, check that it has no bare LF line endings, and convert it if it does.
- When writing files from a shell (heredoc, `printf`, `sed`, `Set-Content`), make sure the output is CRLF.
- Text files are UTF-8 without a byte order mark, except Visual Studio project files, which keep theirs (see `.gitattributes`).
- `.gitattributes` sets `* text=auto eol=crlf`, so the repository stores LF and git checks out CRLF. Do not change that.
