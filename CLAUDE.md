# Notes for Claude

## Line endings

This is a Windows-only project. Every text file you create or edit must use CRLF (`\r\n`) line endings, never bare LF.

- After writing a file, check that it has no bare LF line endings, and convert it if it does.
- When writing files from a shell (heredoc, `printf`, `sed`, `Set-Content`), make sure the output is CRLF.
- Do not use `sed -i` from Git Bash to edit files: it rewrites the whole file with bare LF line endings. Use the Edit tool, or PowerShell with explicit `\r\n`.
- Text files are UTF-8 without a byte order mark, except Visual Studio project files, which keep theirs (see `.gitattributes`).
- `.gitattributes` sets `* -text`, so git does no line-ending conversion: files are committed exactly as written. A file written with LF goes into the repository as LF, so get it right before committing. Do not change that setting.
