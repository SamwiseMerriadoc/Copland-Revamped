# Third-party notices

The text between the lines below is the text of the file "Third-Party Notices" that the Copland Revamped Project
installs on a disk made for a Power Mac 7500 or a Power Mac 7100 (`config/notices/third_party_notices.txt`, written by
`third_party_notices_install` of goldenpatch, with CR line ends on the disk). It names the code of other authors that
the network files contain. `tests/net/wire/check_shipping_pefs.sh --notices` checks that this file holds that text
unchanged; `tests/net/wire/check_lwip_notice.sh` checks the text against the lwIP files the build really uses.

```
Third-Party Notices
===================

This product contains software written by others.


lwIP 2.2.1 (TCP/IP stack)
-------------------------

The lwIP files compiled into this product carry these copyright lines:

  Copyright (c) 2001-2003 Swedish Institute of Computer Science.
  Copyright (c) 2001-2004 Swedish Institute of Computer Science.
  Copyright (c) 2018 Swedish Institute of Computer Science.
  Copyright (c) 2002-2003, Adam Dunkels.
  Copyright (c) 2001-2004 Axon Digital Design B.V., The Netherlands.
  Copyright (c) 2003-2004 Axon Digital Design B.V., The Netherlands.
  Copyright (c) 2002 CITEL Technologies Ltd.
  Copyright (c) 2017 Dirk Ziegelmeier.
  Copyright (c) 2007 Dominik Spies
  Copyright (c) 1997 Global Election Systems Inc.
  Copyright (c) 2010 Inico Technologies Ltd.
  Copyright (c) 2018 Jasper Verschueren
  Copyright (c) 2017 Joel Cunningham, Garmin International, Inc.
  Copyright (c) 2001-2004 Leon Woestenberg
  Copyright (c) 2003-2004 Leon Woestenberg
  Copyright (c) 2003 by Marc Boucher, Services Informatiques (MBSI) inc.
  Copyright (c) 2017 Simon Goldschmidt
  Copyright (c) 2018 Simon Goldschmidt

The lwIP code in this product carries the changes listed in
third_party/lwip/patches/README.md (22 patches); the original files are
unchanged in third_party/lwip/2.2.1 of the project's source.

Licence text (the file COPYING of lwIP 2.2.1, unchanged):

Copyright (c) 2001, 2002 Swedish Institute of Computer Science.
All rights reserved.

Redistribution and use in source and binary forms, with or without modification,
are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice,
   this list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimer in the documentation
   and/or other materials provided with the distribution.
3. The name of the author may not be used to endorse or promote products
   derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR IMPLIED
WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF
MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT
SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT
OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING
IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY
OF SUCH DAMAGE.

The file igmp.h of lwIP carries this licence wording instead (copied from the
file):

Copyright (c) 2002 CITEL Technologies Ltd.
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:
1. Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the distribution.
3. Neither the name of CITEL Technologies Ltd nor the names of its contributors
   may be used to endorse or promote products derived from this software
   without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY CITEL TECHNOLOGIES AND CONTRIBUTORS ``AS IS''
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
ARE DISCLAIMED.  IN NO EVENT SHALL CITEL TECHNOLOGIES OR CONTRIBUTORS BE LIABLE
FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
SUCH DAMAGE.

This file is a contribution to the lwIP TCP/IP stack.
The Swedish Institute of Computer Science and Adam Dunkels
are specifically granted permission to redistribute this
source code.

The file ppp_impl.h of lwIP carries this notice (copied from the file):

Copyright (c) 2003 by Marc Boucher, Services Informatiques (MBSI) inc.
portions Copyright (c) 1997 Global Election Systems Inc.

The authors hereby grant permission to use, copy, modify, distribute,
and license this software and its documentation for any purpose, provided
that existing copyright notices are retained in all copies and that this
notice and the following disclaimer are included verbatim in any
distributions. No written agreement, license, or royalty fee is required
for any of the authorized uses.

THIS SOFTWARE IS PROVIDED BY THE CONTRIBUTORS *AS IS* AND ANY EXPRESS OR
IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
IN NO EVENT SHALL THE CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT,
INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

## Notes (not part of the disk text)

- **Which files.** `config/notices/lwip_used_files.txt` lists the 92 files of lwIP 2.2.1 (paths below
  `third_party/lwip/2.2.1`, sorted) that the shipping build (`make net-ship`, `DEBUG_LINES=0`) compiles or includes. They
  come from the compiler's dependency files (`-MMD`, one `.d` file beside every object in `build/net_ship`), 53 files for
  the 53 objects; `check_lwip_notice.sh --built` repeats that derivation and compares (exit 77, said loudly, where the
  build is not there). Files of lwIP that are not compiled in (the `.c` files of sockets, PPP, IPv6, the other netifs, `COPYING`
  apart) are not listed in the notice.
- **Copyright lines.** The list in the notice is every `Copyright (c)` line of those 92 files, names without e-mail
  addresses, years as written. `check_lwip_notice.sh --stored` checks that the list is exactly that set and that each
  line of each file is in the notice text.
- **Files without a copyright line.** Three listed files carry no `Copyright (c)` line: `lwip/netdb.h` and
  `netif/ppp/ppp_opts.h` (both carry the standard 3-clause BSD wording of lwIP) and `lwip/priv/memp_std.h` (no licence
  text at all; it is part of lwIP and covered by the licence of the release, `COPYING`).
- **dns.c, dns.h, prot/dns.h.** These carry the line `Copyright (c) 2002-2003, Adam Dunkels.` (the DNS client is ported
  from uIP `resolv.c`; the author of the lwIP version is named Jim Pettinato in `dns.c`) and the 3-clause BSD wording, but
  no Swedish Institute of Computer Science line of their own.
- **ppp_impl.h** is a listed file only because lwIP's `init.c` includes it; no PPP code is part of this product
  (`PPP_SUPPORT` is not set, so lwIP's default 0 applies; `init.o` has no `ppp` symbol). Its notice (Marc Boucher / Global Election Systems) is in the disk text because the file is
  compiled in.
- **igmp.h** (CITEL) is the only listed file whose licence wording differs from `COPYING` (clause 3 names CITEL
  Technologies Ltd, the disclaimer names CITEL TECHNOLOGIES); its wording and its closing sentence are in the disk text.
  All other listed files with a licence block (89 files) carry the `COPYING` wording, checked after normalising white
  space and comment marks.
- **Patches.** The patched copy the build uses is `third_party/lwip/2.2.1` plus the 22 patches in
  `third_party/lwip/patches`; none changes a copyright line (checked for the 92 files).
