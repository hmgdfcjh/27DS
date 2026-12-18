function plotDump27ac(T,waves,outdir)
% Plot measured values, without using envelopes for short pulses.
font='Microsoft YaHei'; ink=[.07 .16 .25]; gray=[.36 .43 .51];
red=[.80 .21 .15]; blue=[.08 .32 .75]; orange=[.88 .48 .03]; teal=[0 .51 .40];
colors=[red;gray;blue;orange;teal];
f=figure('Visible','off','Units','pixels','Position',[20 20 1500 1030],...
    'Color','w','PaperPositionMode','auto','InvertHardcopy','off');
guard=onCleanup(@()close(f));
note(.052,.932,.88,.06,'27AC    /    200 W 逆变器突然断载',24,ink)
note(.054,.887,.9,.047,'上排    单相 UV 正峰值断载    ·    母线设定 100 V    ·    检测门限为额定峰值的 1.25 倍    ·    延迟 2 µs 后封锁驱动并停源',12,gray)
for j=1:2
    k=1+(j-1)*6;
    a=panel(j,sprintf('0%d    单相 %d V    /    各方案的端电压',j,T.Vac_V(k)),...
        'UV 电压  /  V','断载后时间  /  µs',[-6 132]);
    for h=1:5
        w=waves{k+h-1}; plot(a,w.us,w.volts(:,1),'Color',colors(h,:),'LineWidth',1.75)
    end
    key(a,{'无保护','仅关断','RC 阻尼','双向 TVS','4.7 Ω 吸能'})
    xline(a,0,':','Color',gray); yline(a,0,':','Color',gray)
end
note(.054,.453,.91,.048,'下排    共用浮置整流桥 ＋ 4.7 Ω 吸能电阻 ＋ 线间 TVS    ·    检测门限为额定峰值的 1.15 倍    ·    右图延迟为 1 µs',12,gray)
a=panel(3,'03    检测到动作的延迟对过压的影响','线间峰值  /  V','总延迟  /  µs',[0 21]);
for j=1:2
    v=24*j; z=(T.Group=="delay" | T.Group=="fast") & T.Mode==1 & T.Vac_V==v;
    [delay,idx]=sort(T.Delay_us(z)); pk=T.LinePk_V(z);
    plot(a,delay,pk(idx),'-o','Color',colors(7-2*j,:),'MarkerFaceColor','w','LineWidth',1.8)
end
z=T.Group=="slowNoTVS"; plot(a,T.Delay_us(z),T.LinePk_V(z),'x','Color',red,'LineWidth',2,'MarkerSize',9)
key(a,{'单相 24 V','单相 48 V','取消 TVS 的 20 µs 点'})
a=panel(4,'04    共用电阻通过的脉冲电流','支路电流  /  A','断载后时间  /  µs',[-2 70]);
styles={'-','-','--','--'}; ids=[67 69 70 72];
for j=1:4
    w=waves{ids(j)}; col=colors(5-2*mod(j-1,2),:);
    plot(a,w.us,w.branches.sink.i,styles{j},'Color',col,'LineWidth',1.6)
end
key(a,{'单相 24 V','单相 48 V','三相 24 V','三相 48 V'})
note(.054,.004,.92,.048,'R2022a   /   50 kHz PWM    ·    交流规格为有效值，纵轴为瞬时量    ·    上排三种附加支路都含关断    ·    全部为模型结果，未计 PCB 和开关器件寄生尖峰',11,gray)
print(f,fullfile(outdir,'dump.png'),'-dpng','-r125')
    function ax=panel(id,tit,yl,xl,xr)
        ax=axes('Parent',f,'Position',[.078+.484*mod(id-1,2) .611-.428*floor((id-1)/2) .386 .213],...
            'NextPlot','add','FontName',font,'FontSize',11,'XColor',ink,'YColor',ink,'Box','off',...
            'XGrid','on','YGrid','on','GridAlpha',.14);
        xlim(ax,xr);
        title(ax,tit,'FontName',font,'FontSize',15,'FontWeight','bold','Color',ink);
        ylabel(ax,yl,'FontName',font); xlabel(ax,xl,'FontName',font);
    end
    function key(ax,labels)
        pos=ax.Position; l=legend(ax,labels,'Box','off','Location','southoutside',...
            'FontName',font,'FontSize',10,'Orientation','horizontal','AutoUpdate','off');
        ax.Position=pos; l.Position(2)=pos(2)-.093;
    end
    function note(x,y,ww,hh,t,sz,c)
        annotation(f,'textbox',[x y ww hh],'String',t,'FontSize',sz,'Color',c,...
            'FontName',font,'EdgeColor','none','VerticalAlignment','middle');
    end
end
