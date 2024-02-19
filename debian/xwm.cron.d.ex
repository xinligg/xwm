#
# Regular cron jobs for the xwm package.
#
0 4	* * *	root	[ -x /usr/bin/xwm_maintenance ] && /usr/bin/xwm_maintenance
