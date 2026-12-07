# UPSTREAM_SYNC.md: naya Explorer++ version aaye to kya karna hai

Branches: `master` = upstream (derceg) ki saaf copy, `custom` = hamara kaam.
Remotes: `origin` = apna fork (Suryag0), `upstream` = derceg/explorerplusplus.

1. GitHub par apne fork me **Sync fork** dabao (master update ho jayega).
2. Terminal me: `git fetch upstream`
3. `custom` branch me merge/rebase karo: `git checkout custom` fir `git merge upstream/master`
4. Conflict aaye to Claude Code ko bolo: **"UPSTREAM_SYNC.md ke hisaab se sync karo"**
   (wo `CUSTOMIZATIONS.md` dekhkar conflicts theek karega).
5. `git push` karo. GitHub Actions build chalega, check karo ki pass hua.
