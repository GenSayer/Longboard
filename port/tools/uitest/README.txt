Scripts that drive netsurf.exe through Windows messages and take screenshots,
for testing the win32legacy interface on the build host.

They were written in one session, so each starts with hard-coded paths: set $s
to a scratch folder and $root to the tree.  A scratch folder needs a copy of
NetSurf\Choices with enable_javascript:1 beside the exe under test.

  uidrive.ps1  helpers, dot-sourced by the others
  ui_t1        Find, right-click, preview, View Source, Options
  ui_t2        menus, Save, Open File, downloads (uses dlserver.py)
  ui_t3        -Target pdf or hp: print port/test/print_test.html.  Printing to
               the PDF printer makes it the Windows default printer
  ui_t4        tabs and the + button
  ui_t5        Save As PDF of port/test/pdf_test.html
  ui_t6        type-ahead and bookmarks (uses dlserver.py)
  rebuild.ps1  both compilers; -Fe drops the frontend's objects
  pbuild.cmd   a build in its own OUTDIR with other OPT_CFLAGS
  dlserver.py  local test server; exits by itself after 100 s

Drive netsurf.exe only.  Nothing here should open the user's own browser.
