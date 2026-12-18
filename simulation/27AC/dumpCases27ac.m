function c=dumpCases27ac
% Every branch is fitted throughout the pre-event cycle. Angles refer to UV.
c=struct([]);
for m=1:2
    for v=[24 48 36]
        for kind=["bare" "cut" "RC" "TVS" "sink" "both"]
            one(m,v,kind,"main")
        end
    end
end
for v=[24 48]
    for R=[3.3 6.8 10]
        one(1,v,"sink","R"); c(end).Sink_Ohm=R;
    end
    for rc=[4.7 10; 22 4.7; 47 3.3]'
        one(1,v,"RC","damping"); c(end).RC_uF=rc(1); c(end).RC_Ohm=rc(2);
    end
    for kind=["RC" "TVS"]
        one(1,v,kind,"alone"); c(end).Trip=false;
    end
    one(1,v,"TVS","lowKnee"); knee(83.3);
    for kind=["RC" "TVS" "sink"]
        one(1,v,kind,"fine"); c(end).Step_ns=25;
    end
end
for m=1:2
    for v=[24 36 48]
        one(m,v,"bridge","shared")
    end
end
for m=1:2
    for v=[24 36 48]
        fast(m,v,"fast")
    end
end
for m=1:2
    for v=[24 48]
        fast(m,v,"bus85"); c(end).Set_V=85;
        fast(m,v,"lowLC"); c(end).L_uH=270; c(end).C_uF=2.09; c(end).DC_uF=2179;
        fast(m,v,"highL"); c(end).L_uH=396; c(end).C_uF=2.09;
        fast(m,v,"path"); c(end).Path_uH=2;
        fast(m,v,"fineShared"); c(end).Step_ns=25;
        fast(m,v,"fixed"); c(end).Threshold_V=78;
        for a=[0 30 60 270]
            fast(m,v,"phase"); c(end).Angle_deg=a;
            % A zero-current disconnection may never trip. Observe bus regulation.
            if m==1 && a==0, c(end).Tail_ms=80; end
        end
    end
end
for v=[24 48]
    for delay=[.5 2 5 10 20]
        fast(1,v,"delay"); c(end).Delay_us=delay;
    end
    fast(1,v,"slowNoTVS"); c(end).Scheme="bridge"; c(end).Knee_V=0;
    c(end).Rd_Ohm=0; c(end).Delay_us=20;
    one(1,v,"TVS","openSink"); c(end).Threshold_V=1.15*sqrt(2)*v; c(end).Delay_us=1;
    fast(1,v,"long"); c(end).Tail_ms=80;
    fast(1,v,"sourceOn"); c(end).StopDC=false; c(end).Tail_ms=80;
end
for v=[24 48]
    for R=[3.3 3.9 5.6]
        fast(1,v,"fastR"); c(end).Sink_Ohm=R;
    end
end
for v=[24 48]
    for ceiling=[0 95]
        fast(1,v,"dcGuard"); c(end).Angle_deg=0; c(end).Set_V=85;
        c(end).Tail_ms=80; c(end).BusTrip_V=ceiling;
    end
end
    function fast(mode,vac,group)
        one(mode,vac,"backup",group)
        c(end).Threshold_V=1.15*sqrt(2)*vac;
        c(end).Delay_us=1;
    end
    function one(mode,vac,scheme,group)
        s.ID=numel(c)+1; s.Group=group; s.Mode=mode; s.Vac_V=vac;
        s.Scheme=scheme; s.Set_V=100; s.Step_ns=50; s.Tail_ms=4; s.Angle_deg=90;
        s.L_uH=330; s.C_uF=2.2; s.DC_uF=2723;
        s.Trip=scheme~="bare"; s.StopDC=true;
        s.Threshold_V=1.25*sqrt(2)*vac; s.Delay_us=2;
        s.RC_uF=0; s.RC_Ohm=0; s.Knee_V=0; s.Rd_Ohm=0; s.Sink_Ohm=0;
        s.Path_uH=0; s.BusTrip_V=0;
        if scheme=="RC", s.RC_uF=10; s.RC_Ohm=10; end
        if any(scheme==["bridge" "backup"]), s.Path_uH=.5; end
        if any(scheme==["sink" "both" "bridge" "backup"]), s.Sink_Ohm=4.7; end
        if isempty(c), c=s; else, c(end+1)=s; end
        if any(scheme==["TVS" "both" "backup"]), knee(92.1); end
    end
    function knee(x)
        c(end).Knee_V=x; c(end).Rd_Ohm=(121-x)/(42.1-.005);
    end
end
