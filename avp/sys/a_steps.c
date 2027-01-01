/* The buttons for picture frame: "from-to:buttons[,x,y] ...", see a_host.c */
#include <stdio.h>
#include <string.h>
#include "a_sys.h"
int A_Steps( const char *p, int frame, float *x, float *y )
{
	static const char names[] = "ABXYSUDLRlr";
	int pad = 0, a, b, n;
	while ( p && *p )
	{
		if ( sscanf( p, "%d-%d:%n", &a, &b, &n ) >= 2 )
		{
			if ( frame >= a && frame <= b )
			{
				const char *q = p + n;
				for ( ; *q && *q != ' ' && *q != ','; q++ )
					if ( strchr( names, *q ) )
						pad |= 1 << ( strchr( names, *q ) - names );
				if ( *q == ',' )
					sscanf( q, ",%f,%f", x, y );
			}
		}
		p = strchr( p, ' ' );
		p = p ? p + 1 : NULL;
	}
	return pad;
}
