//
//  NNThread.h -Not Nextstep Thread?
//				Nigel's Nice Thread?
//
// 	Revision 1.2, Tuesday May 25 2004
//
//  Created by Nigel Pearson on Tue Nov 28 2000.
//  Public Domain. No rights reserved.
//

#import <Cocoa/Cocoa.h>

#import <mach/mach.h>
#import <mach/kern_return.h>

@interface NNThread : NSObject
{
	id					object;
	SEL					sel;
	thread_t			machThread;
	NSAutoreleasePool	*pool;
	BOOL				allocPool,
						completed,
						suspended;
}

- (NNThread *) initWithAutoReleasePool;
- (NNThread *) initSuspended: (BOOL) startSuspended
		 withAutoreleasePool: (BOOL) allocatePool;

- (void) perform: (SEL)action	of: (id)receiver;
- (void) resume;
- (BOOL) start;
- (void) suspend;
- (void) terminate;

@end

typedef enum _NNTimeUnits
{
	NNnanoSeconds  = 1,
	NNmicroSeconds = 2,
	NNmilliSeconds = 3,
	NNseconds = 4
}
NNTimeUnits;

#import <sys/time.h>

@interface NNTimer : NNThread
{
	struct timespec	delay;
	BOOL			repeating;
	id				timerObject;
	SEL				timerSel;
}

- (NNTimer *) initWithAutoRelPool;

- (void) changeIntervalTo: (int)number	units: (NNTimeUnits)units;
- (void) invalidate;

- (void) perform: (SEL)action     of: (id)receiver
		   after: (int)number  units: (NNTimeUnits)units;

- (void) repeat: (SEL)action      of: (id)receiver
		  every: (int)number   units: (NNTimeUnits)units;

@end