# Supplemental frontend notices

Two locked npm packages do not include their license text in the installed archive.
The build uses these checked-in upstream notices only for the exact listed versions;
an unknown package without license text stops the build for review.

| Package | Upstream notice | Retrieved |
| --- | --- | --- |
| @radix-ui/react-compose-refs 1.1.2 | https://github.com/radix-ui/primitives/blob/main/LICENSE | 2026-11-30 |
| react-remove-scroll-bar 2.3.8 | https://github.com/theKashey/react-remove-scroll-bar/blob/master/LICENSE | 2026-11-30 |

The copied files preserve the upstream copyright holders and full MIT terms.
This folder supplements, not replaces, the installed dependency notices.
