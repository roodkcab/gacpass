#pragma once
#import <Foundation/Foundation.h>

// Called on a worker thread. A pairing request stays open until completion.
NSDictionary* SafariRequest(NSDictionary* message);
