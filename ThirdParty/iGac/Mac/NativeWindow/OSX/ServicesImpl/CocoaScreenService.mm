//
//  CocoaScreenService.cpp
//  GacTest
//
//  Created by Robert Bu on 12/2/14.
//  Copyright (c) 2014 Robert Bu. All rights reserved.
//

#include "CocoaScreenService.h"

#include "../CocoaHelper.h"
#include "../CocoaWindow.h"

namespace vl {
    
    namespace presentation {
        
        namespace osx {

            static CGDirectDisplayID GetDisplayId(NSScreen* screen)
            {
                return [[[screen deviceDescription] objectForKey:@"NSScreenNumber"] unsignedIntValue];
            }

            CocoaScreen::CocoaScreen(NSScreen* _screen):
                displayId(GetDisplayId(_screen))
            {
                SetScreen(_screen);
            }

            CocoaScreen::~CocoaScreen()
            {
                [screen release];
            }

            void CocoaScreen::SetScreen(NSScreen* _screen)
            {
                [_screen retain];
                [screen release];
                screen = _screen;
            }
            
            NativeRect CocoaScreen::GetBounds()
            {
                NSRect r = [screen frame];
                return NativeRect(r.origin.x,
                            r.origin.y,
                            r.origin.x + r.size.width,
                            r.origin.y + r.size.height);
            }

            NativeRect CocoaScreen::GetClientBounds()
            {
                NSRect r = [screen visibleFrame];
                CGFloat height = [screen frame].size.height;
                // Match CocoaWindow's top-down point coordinates and exclude
                // the menu bar and Dock when positioning native popups.
                return NativeRect(NSMinX(r),
                            height - NSMaxY(r),
                            NSMaxX(r),
                            height - NSMinY(r));
            }
            
            WString CocoaScreen::GetName()
            {
                return L"?";
            }
            
            bool CocoaScreen::IsPrimary()
            {
                return screen == [NSScreen mainScreen];
            }

            double CocoaScreen::GetScalingX()
            {
                // AppKit window, screen and input coordinates are already in
                // device-independent points. CoreGraphics applies the backing
                // scale only while drawing into the Retina backing store.
                return 1.0;
            }

            double CocoaScreen::GetScalingY()
            {
                return 1.0;
            }

            CocoaScreenService::CocoaScreenService()
            {
                RefreshScreenInformation();
                screenParametersObserver = [[NSNotificationCenter defaultCenter]
                    addObserverForName:NSApplicationDidChangeScreenParametersNotification
                                object:nil
                                 queue:nil
                            usingBlock:^(NSNotification* notification)
                {
                    RefreshScreenInformation();
                }];
            }

            CocoaScreenService::~CocoaScreenService()
            {
                [[NSNotificationCenter defaultCenter] removeObserver:screenParametersObserver];
            }

            void CocoaScreenService::RefreshScreenInformation()
            {
                screens.Clear();
                
                NSArray* nsscreens = [NSScreen screens];
                [nsscreens enumerateObjectsUsingBlock:^(id obj, NSUInteger idx, BOOL *stop)
                {
                    NSScreen* nsscreen = (NSScreen*)obj;
                    CGDirectDisplayID displayId = GetDisplayId(nsscreen);
                    for(vint i=0;i<knownScreens.Count();i++)
                    {
                        if(knownScreens[i]->displayId == displayId)
                        {
                            knownScreens[i]->SetScreen(nsscreen);
                            screens.Add(knownScreens[i]);
                            return;
                        }
                    }
                    
                    auto screen = Ptr(new CocoaScreen(nsscreen));
                    knownScreens.Add(screen);
                    screens.Add(screen);
                }];
            }

            CocoaScreen* CocoaScreenService::FindScreen(NSScreen* screen)
            {
                for(vint i=0;i<screens.Count();i++)
                {
                    if(screens[i]->screen == screen)
                    {
                        return screens[i].Obj();
                    }
                }
                return nullptr;
            }
            
            vint CocoaScreenService::GetScreenCount()
            {
                return screens.Count();
            }
            
            INativeScreen* CocoaScreenService::GetScreen(vint index)
            {
                return screens[index].Obj();
            }
            
            INativeScreen* CocoaScreenService::GetScreen(INativeWindow* window)
            {
                CocoaWindow* wnd = dynamic_cast<CocoaWindow*>(window);
                NSScreen* windowScreen = GetWindowScreen(wnd ? wnd->GetNativeWindow() : nil);
                if(auto screen = FindScreen(windowScreen))
                {
                    return screen;
                }
                
                // NSScreen objects could have been replaced before the notification arrives.
                RefreshScreenInformation();
                if(auto screen = FindScreen(windowScreen))
                {
                    return screen;
                }
                return screens.Count() > 0 ? screens[0].Obj() : nullptr;
            }
            
        }

    }

}
