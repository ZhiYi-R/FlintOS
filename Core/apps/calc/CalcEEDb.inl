/*
 * Curated EE Textbook Formula Database (.rodata only, 0 B RAM).
 * Included directly by CalcEE.cpp; scanned by Scripts/gen_cjk_font.py for CJK glyphs.
 *
 * Domains:
 *   1. EE_CAT_CKT    - Circuit Theory & Electromagnetics (邱关源《电路》+ 电磁场)
 *   2. EE_CAT_SIG    - Signals & Systems (郑君里 / Oppenheim)
 *   3. EE_CAT_ANALOG - Analog Electronics (童诗白 / Razavi)
 *   4. EE_CAT_RF     - High-Frequency & Microwave (张肃文 / Pozar)
 *   5. EE_CAT_CTRL   - Automatic Control Theory (胡寿松)
 *   6. EE_CAT_DSP    - Digital Signal Processing (程佩青 / Oppenheim)
 *   7. EE_CAT_TOOL   - SMPS Power, Digital Circuits, Phasors & Constants
 */

static const EeFormulaEntry kEeFormulas[] = {
    /* ==================== 1. Circuit Theory & EM (EE_CAT_CKT) ==================== */
    {
        EE_CAT_CKT, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL | EE_FLAG_E24_HINT,
        "Ohm's Law V=I*R", "欧姆定律 V=IR", "ohm law voltage current resistance",
        "V=I*R", "I*R", NULL, NULL, 0.0, 0.0,
        { { "V", "V", "" }, { "I", "A", "10m" }, { "R", "Ohm", "1k" } }
    },
    {
        EE_CAT_CKT, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "Power P=V*I", "电功率 P=VI", "power watt voltage current vi",
        "P=V*I", "V*I", NULL, NULL, 0.0, 0.0,
        { { "P", "W", "" }, { "V", "V", "12" }, { "I", "A", "0.5" } }
    },
    {
        EE_CAT_CKT, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL | EE_FLAG_E24_HINT,
        "Power P=V^2/R", "电阻功率 V^2/R", "power resistor v2/r dissipation",
        "P=V^2/R", "V^2/R", NULL, NULL, 0.0, 0.0,
        { { "P", "W", "" }, { "V", "V", "5" }, { "R", "Ohm", "100" } }
    },
    {
        EE_CAT_CKT, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL | EE_FLAG_E24_HINT,
        "Power P=I^2*R", "焦耳功耗 I^2R", "power joule current i2r loss",
        "P=I^2*R", "I^2*R", NULL, NULL, 0.0, 0.0,
        { { "P", "W", "" }, { "I", "A", "0.1" }, { "R", "Ohm", "100" } }
    },
    {
        EE_CAT_CKT, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL | EE_FLAG_E24_HINT,
        "Parallel R1 || R2", "电阻阻抗并联", "parallel resistor impedance r1 r2",
        "Rp=(R1*R2)/(R1+R2)", "(R1*R2)/(R1+R2)", NULL, NULL, 0.0, 0.0,
        { { "Rp", "Ohm", "" }, { "R1", "Ohm", "10k" }, { "R2", "Ohm", "10k" } }
    },
    {
        EE_CAT_CKT, EE_KIND_EQ, 4, EE_FLAG_POSITIVE_SOL | EE_FLAG_E24_HINT,
        "Voltage Divider", "电阻分压公式", "divider voltage r1 r2 vo vi",
        "Vo=Vi*R2/(R1+R2)", "Vi*R2/(R1+R2)", NULL, NULL, 0.0, 0.0,
        { { "Vo", "V", "" }, { "Vi", "V", "5" }, { "R1", "Ohm", "10k" }, { "R2", "Ohm", "10k" } }
    },
    {
        EE_CAT_CKT, EE_KIND_EQ, 4, EE_FLAG_POSITIVE_SOL | EE_FLAG_E24_HINT,
        "Current Divider", "电阻分流公式", "current divider parallel branch",
        "I1=It*R2/(R1+R2)", "It*R2/(R1+R2)", NULL, NULL, 0.0, 0.0,
        { { "I1", "A", "" }, { "It", "A", "10m" }, { "R1", "Ohm", "1k" }, { "R2", "Ohm", "2k" } }
    },
    {
        EE_CAT_CKT, EE_KIND_EQ, 4, EE_FLAG_POSITIVE_SOL | EE_FLAG_E24_HINT,
        "Delta -> Y Transform", "三角转星形等效", "delta wye star transform ra rb rc",
        "R1=Rb*Rc/(Ra+Rb+Rc)", "Rb*Rc/(Ra+Rb+Rc)", NULL, NULL, 0.0, 0.0,
        { { "R1", "Ohm", "" }, { "Ra", "Ohm", "100" }, { "Rb", "Ohm", "100" }, { "Rc", "Ohm", "100" } }
    },
    {
        EE_CAT_CKT, EE_KIND_EQ, 4, EE_FLAG_POSITIVE_SOL | EE_FLAG_E24_HINT,
        "Y -> Delta Transform", "星形转三角等效", "wye star delta transform r1 r2 r3",
        "Ra=(R1*R2+R2*R3+R3*R1)/R1", "(R1*R2+R2*R3+R3*R1)/R1", NULL, NULL, 0.0, 0.0,
        { { "Ra", "Ohm", "" }, { "R1", "Ohm", "33" }, { "R2", "Ohm", "33" }, { "R3", "Ohm", "33" } }
    },
    {
        EE_CAT_CKT, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "Max Power Transfer", "最大功率传输", "thevenin max power transfer match",
        "Pm=Vth^2/(4*Rs)", "Vth^2/(4*Rs)", NULL, NULL, 0.0, 0.0,
        { { "Pm", "W", "" }, { "Vth", "V", "10" }, { "Rs", "Ohm", "50" } }
    },
    {
        EE_CAT_CKT, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL | EE_FLAG_E24_HINT,
        "Capacitive Reactance", "电容容抗 Xc", "xc capacitor reactance impedance",
        "Xc=1/(2*pi*f*C)", "1/(2*pi*f*C)", NULL, NULL, 0.0, 0.0,
        { { "Xc", "Ohm", "" }, { "f", "Hz", "1k" }, { "C", "F", "100n" } }
    },
    {
        EE_CAT_CKT, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL | EE_FLAG_E24_HINT,
        "Inductive Reactance", "电感感抗 Xl", "xl inductor reactance impedance",
        "Xl=2*pi*f*L", "2*pi*f*L", NULL, NULL, 0.0, 0.0,
        { { "Xl", "Ohm", "" }, { "f", "Hz", "100k" }, { "L", "H", "10u" } }
    },
    {
        EE_CAT_CKT, EE_KIND_EQ, 4, EE_FLAG_POSITIVE_SOL,
        "RLC Impedance |Z|", "串联RLC总阻抗模", "rlc series impedance magnitude",
        "Z=sqrt(R^2+(Xl-Xc)^2)", "sqrt(R^2+(Xl-Xc)^2)", NULL, NULL, 0.0, 0.0,
        { { "Z", "Ohm", "" }, { "R", "Ohm", "30" }, { "Xl", "Ohm", "80" }, { "Xc", "Ohm", "40" } }
    },
    {
        EE_CAT_CKT, EE_KIND_EQ, 4, EE_FLAG_NONE,
        "Impedance Phase deg", "RLC阻抗相角", "rlc impedance phase angle deg",
        "phi=atan((Xl-Xc)/R)*180/pi", "atan((Xl-Xc)/R)*180/pi", NULL, NULL, 0.0, 0.0,
        { { "phi", "deg", "" }, { "R", "Ohm", "30" }, { "Xl", "Ohm", "80" }, { "Xc", "Ohm", "40" } }
    },
    {
        EE_CAT_CKT, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "Capacitor Energy", "电容储能", "capacitor energy joule 1/2 cv2",
        "E=0.5*C*V^2", "0.5*C*V^2", NULL, NULL, 0.0, 0.0,
        { { "E", "J", "" }, { "C", "F", "1000u" }, { "V", "V", "12" } }
    },
    {
        EE_CAT_CKT, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "Inductor Energy", "电感储能", "inductor energy joule 1/2 li2",
        "E=0.5*L*I^2", "0.5*L*I^2", NULL, NULL, 0.0, 0.0,
        { { "E", "J", "" }, { "L", "H", "10m" }, { "I", "A", "2" } }
    },
    {
        EE_CAT_CKT, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL | EE_FLAG_E24_HINT,
        "RC Time Constant", "RC时间常数", "rc time constant tau",
        "tau=R*C", "R*C", NULL, NULL, 0.0, 0.0,
        { { "tau", "s", "" }, { "R", "Ohm", "10k" }, { "C", "F", "100n" } }
    },
    {
        EE_CAT_CKT, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL | EE_FLAG_E24_HINT,
        "RL Time Constant", "RL时间常数", "rl time constant tau l/r",
        "tau=L/R", "L/R", NULL, NULL, 0.0, 0.0,
        { { "tau", "s", "" }, { "L", "H", "10m" }, { "R", "Ohm", "100" } }
    },
    {
        EE_CAT_CKT, EE_KIND_EQ, 5, EE_FLAG_NONE,
        "1st-Order 3-Elem", "一阶电路三要素法", "three element first order transient",
        "y=yinf+(y0-yinf)*exp(-t/tau)", "yinf+(y0-yinf)*exp(-t/tau)", NULL, NULL, 0.0, 0.0,
        { { "y", "", "" }, { "y0", "init", "0" }, { "yinf", "ss", "5" }, { "tau", "s", "1m" }, { "t", "s", "1m" } }
    },
    {
        EE_CAT_CKT, EE_KIND_EQ, 4, EE_FLAG_POSITIVE_SOL,
        "Mutual Coupling k", "互感耦合系数k", "mutual inductance coupling k m l1 l2",
        "k=M/sqrt(L1*L2)", "M/sqrt(L1*L2)", NULL, NULL, 0.0, 0.0,
        { { "k", "", "" }, { "M", "H", "2m" }, { "L1", "H", "4m" }, { "L2", "H", "9m" } }
    },
    {
        EE_CAT_CKT, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "Transformer Z Refl", "理想变压器阻抗折合", "transformer reflected impedance turns ratio",
        "Zp=Zl*n^2", "Zl*n^2", NULL, NULL, 0.0, 0.0,
        { { "Zp", "Ohm", "" }, { "Zl", "Ohm", "8" }, { "n", "N1/N2", "4" } }
    },
    {
        EE_CAT_CKT, EE_KIND_EQ, 4, EE_FLAG_POSITIVE_SOL,
        "AC Active Power P", "交流有功功率", "ac active real power p ui cos phi",
        "P=U*I*cos(phi*pi/180)", "U*I*cos(phi*pi/180)", NULL, NULL, 0.0, 0.0,
        { { "P", "W", "" }, { "U", "V", "220" }, { "I", "A", "5" }, { "phi", "deg", "30" } }
    },
    {
        EE_CAT_CKT, EE_KIND_EQ, 4, EE_FLAG_POSITIVE_SOL,
        "3-Phase Active P", "对称三相有功功率", "three phase power sqrt3 ul il cos",
        "P=sqrt(3)*Ul*Il*cos(phi*pi/180)", "sqrt(3)*Ul*Il*cos(phi*pi/180)", NULL, NULL, 0.0, 0.0,
        { { "P", "W", "" }, { "Ul", "V", "380" }, { "Il", "A", "10" }, { "phi", "deg", "30" } }
    },
    {
        EE_CAT_CKT, EE_KIND_EQ, 5, EE_FLAG_POSITIVE_SOL | EE_FLAG_E24_HINT,
        "PF Correction Cap", "功率因数补偿电容", "power factor correction capacitor pfc",
        "C=P*(tan(a1)-tan(a2))/(2*pi*f*U^2)", "P*(tan(a1*pi/180)-tan(a2*pi/180))/(2*pi*50*U^2)", NULL, NULL, 0.0, 0.0,
        { { "C", "F", "" }, { "P", "W", "1k" }, { "U", "V", "220" }, { "a1", "deg", "53.1" }, { "a2", "deg", "18.2" } }
    },
    {
        EE_CAT_CKT, EE_KIND_EQ, 4, EE_FLAG_POSITIVE_SOL,
        "Parallel Plate Cap", "平行板电容量", "parallel plate capacitor eps area d",
        "C=eps0*er*A/d", "8.8541878e-12*er*A/d", NULL, NULL, 0.0, 0.0,
        { { "C", "F", "" }, { "er", "", "4.4" }, { "A", "m2", "1e-4" }, { "d", "m", "1m" } }
    },
    {
        EE_CAT_CKT, EE_KIND_EQ, 5, EE_FLAG_POSITIVE_SOL,
        "Solenoid Inductance", "长螺线管电感量", "solenoid coil inductance mu n a l",
        "L=mu0*ur*N^2*A/l", "1.256637e-6*ur*N^2*A/l", NULL, NULL, 0.0, 0.0,
        { { "L", "H", "" }, { "ur", "", "1" }, { "N", "turns", "100" }, { "A", "m2", "1e-4" }, { "l", "m", "50m" } }
    },
    {
        EE_CAT_CKT, EE_KIND_EQ, 4, EE_FLAG_POSITIVE_SOL,
        "Wire Resistance", "导线电阻计算", "wire resistance rho length area copper",
        "R=rho*L/A", "rho*L/A", NULL, NULL, 0.0, 0.0,
        { { "R", "Ohm", "" }, { "rho", "Ohm*m", "1.72e-8" }, { "L", "m", "10" }, { "A", "m2", "1e-6" } }
    },

    /* ==================== 2. Signals & Systems (EE_CAT_SIG) ==================== */
    {
        EE_CAT_SIG, EE_KIND_EQ, 5, EE_FLAG_POSITIVE_SOL | EE_FLAG_PLOT_TIME,
        "RC Step Response", "RC一阶阶跃响应", "rc step response tau exp transient",
        "v=V0*(1-exp(-t/(R*C)))", "V0*(1-exp(-t/(R*C)))",
        "($1)*(1-exp(-x/(($2)*($3))))", NULL, 0.0, 0.005,
        { { "v", "V", "" }, { "V0", "V", "5" }, { "R", "Ohm", "10k" }, { "C", "F", "100n" }, { "t", "s", "1m" } }
    },
    {
        EE_CAT_SIG, EE_KIND_EQ, 5, EE_FLAG_POSITIVE_SOL,
        "RC Natural Decay", "RC零输入指数衰减", "rc zero input decay natural exp",
        "v=V0*exp(-t/(R*C))", "V0*exp(-t/(R*C))", NULL, NULL, 0.0, 0.0,
        { { "v", "V", "" }, { "V0", "V", "5" }, { "R", "Ohm", "10k" }, { "C", "F", "100n" }, { "t", "s", "1m" } }
    },
    {
        EE_CAT_SIG, EE_KIND_EQ, 5, EE_FLAG_POSITIVE_SOL | EE_FLAG_PLOT_TIME,
        "RL Current Rise", "RL一阶电流阶跃", "rl step current rise transient",
        "i=(V0/R)*(1-exp(-R*t/L))", "(V0/R)*(1-exp(-R*t/L))",
        "(($1)/($2))*(1-exp(-($2)*x/($3)))", NULL, 0.0, 0.001,
        { { "i", "A", "" }, { "V0", "V", "12" }, { "R", "Ohm", "100" }, { "L", "H", "10m" }, { "t", "s", "100u" } }
    },
    {
        EE_CAT_SIG, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL | EE_FLAG_E24_HINT,
        "RLC Natural Freq w0", "RLC固有角频率w0", "rlc natural omega0 w0 resonant",
        "w0=1/sqrt(L*C)", "1/sqrt(L*C)", NULL, NULL, 0.0, 0.0,
        { { "w0", "rad/s", "" }, { "L", "H", "1m" }, { "C", "F", "1u" } }
    },
    {
        EE_CAT_SIG, EE_KIND_EQ, 4, EE_FLAG_POSITIVE_SOL | EE_FLAG_E24_HINT,
        "Series RLC Damping", "串联RLC阻尼比", "rlc damping zeta series",
        "z=(R/2)*sqrt(C/L)", "(R/2)*sqrt(C/L)", NULL, NULL, 0.0, 0.0,
        { { "z", "", "" }, { "R", "Ohm", "100" }, { "L", "H", "10m" }, { "C", "F", "1u" } }
    },
    {
        EE_CAT_SIG, EE_KIND_EQ, 4, EE_FLAG_POSITIVE_SOL | EE_FLAG_E24_HINT,
        "Parallel RLC Damping", "并联RLC阻尼比", "rlc damping zeta parallel",
        "z=1/(2*R)*sqrt(L/C)", "sqrt(L/C)/(2*R)", NULL, NULL, 0.0, 0.0,
        { { "z", "", "" }, { "R", "Ohm", "1k" }, { "L", "H", "10m" }, { "C", "F", "1u" } }
    },
    {
        EE_CAT_SIG, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "RLC Neper Freq alpha", "串联RLC衰减系数", "rlc neper attenuation alpha r/2l",
        "a=R/(2*L)", "R/(2*L)", NULL, NULL, 0.0, 0.0,
        { { "a", "Np/s", "" }, { "R", "Ohm", "100" }, { "L", "H", "10m" } }
    },
    {
        EE_CAT_SIG, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL | EE_FLAG_E24_HINT,
        "Critical Damp R", "串联RLC临界阻尼电阻", "critical damping resistance 2*sqrt(l/c)",
        "Rc=2*sqrt(L/C)", "2*sqrt(L/C)", NULL, NULL, 0.0, 0.0,
        { { "Rc", "Ohm", "" }, { "L", "H", "10m" }, { "C", "F", "1u" } }
    },
    {
        EE_CAT_SIG, EE_KIND_EQ, 2, EE_FLAG_POSITIVE_SOL,
        "Fundamental Ang w0", "周期信号基波角频率", "fundamental angular frequency period",
        "w0=2*pi/T", "2*pi/T", NULL, NULL, 0.0, 0.0,
        { { "w0", "rad/s", "" }, { "T", "s", "1m" } }
    },
    {
        EE_CAT_SIG, EE_KIND_EQ, 3, EE_FLAG_NONE | EE_FLAG_PLOT_SINC,
        "Rect Pulse Sa(x)", "矩形脉冲频谱Sa", "sinc sa rectangular pulse spectrum bandwidth",
        "Y=sin(pi*f*tau)/(pi*f*tau)", "sin(pi*f*tau)/(pi*f*tau)",
        "abs(sin(pi*x*($2))/(pi*x*($2)))", NULL, 0.01, 4000.0,
        { { "Y", "", "" }, { "f", "Hz", "500" }, { "tau", "s", "1m" } }
    },
    {
        EE_CAT_SIG, EE_KIND_EQ, 2, EE_FLAG_POSITIVE_SOL,
        "Nyquist Sampling", "奈奎斯特采样定理", "nyquist sampling fs fmax",
        "fs=2*fmax", "2*fmax", NULL, NULL, 0.0, 0.0,
        { { "fs", "Hz", "" }, { "fmax", "Hz", "20k" } }
    },
    {
        EE_CAT_SIG, EE_KIND_EQ, 2, EE_FLAG_POSITIVE_SOL,
        "Voltage Gain (dB)", "电压增益分贝", "db voltage gain log10 av",
        "Gdb=20*log10(Av)", "20*log10(Av)", NULL, NULL, 0.0, 0.0,
        { { "Gdb", "dB", "" }, { "Av", "V/V", "10" } }
    },
    {
        EE_CAT_SIG, EE_KIND_EQ, 2, EE_FLAG_POSITIVE_SOL,
        "Power Gain (dB)", "功率增益分贝", "db power gain log10 ap",
        "Gdb=10*log10(Ap)", "10*log10(Ap)", NULL, NULL, 0.0, 0.0,
        { { "Gdb", "dB", "" }, { "Ap", "W/W", "2" } }
    },
    {
        EE_CAT_SIG, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "Shannon Capacity", "香农信道容量", "shannon channel capacity bandwidth snr",
        "C=B*ln(1+SNR)/ln(2)", "B*ln(1+SNR)/ln(2)", NULL, NULL, 0.0, 0.0,
        { { "C", "bps", "" }, { "B", "Hz", "1M" }, { "SNR", "lin", "15" } }
    },
    {
        EE_CAT_SIG, EE_KIND_TMPL, 1, EE_FLAG_NONE,
        "Laplace Transform", "拉普拉斯正变换", "laplace transform s domain",
        "L{f(t)}=laplace(f,t,s)", "laplace($0,t,s)", NULL, NULL, 0.0, 0.0,
        { { "f(t)", "expr", "exp(-a*t)*sin(w*t)" } }
    },
    {
        EE_CAT_SIG, EE_KIND_TMPL, 1, EE_FLAG_NONE,
        "Inverse Laplace", "拉普拉斯逆变换", "ilaplace inverse transform",
        "L^-1{F(s)}=ilaplace(F,s,t)", "ilaplace($0,s,t)", NULL, NULL, 0.0, 0.0,
        { { "F(s)", "expr", "1/(s*(s+1))" } }
    },
    {
        EE_CAT_SIG, EE_KIND_TMPL, 1, EE_FLAG_NONE,
        "Partial Fractions", "部分分式展开", "partfrac residue s domain",
        "partfrac(F(s),s)", "partfrac($0,s)", NULL, NULL, 0.0, 0.0,
        { { "F(s)", "expr", "1/(s*(s+1)*(s+2))" } }
    },
    {
        EE_CAT_SIG, EE_KIND_TMPL, 2, EE_FLAG_NONE,
        "Fourier an & bn", "傅里叶三角级数系数", "fourier series an bn periodic",
        "[an,bn]=fourier(f,t,T,n)", "[fourier_an($0,t,$1,n),fourier_bn($0,t,$1,n)]", NULL, NULL, 0.0, 0.0,
        { { "f(t)", "expr", "t" }, { "T", "per", "2*pi" } }
    },
    {
        EE_CAT_SIG, EE_KIND_TMPL, 2, EE_FLAG_NONE,
        "Fourier Complex cn", "傅里叶复指数系数cn", "fourier complex exponential cn",
        "cn=fourier_cn(f,t,T,n)", "fourier_cn($0,t,$1,n)", NULL, NULL, 0.0, 0.0,
        { { "f(t)", "expr", "exp(-t)" }, { "T", "per", "1" } }
    },
    {
        EE_CAT_SIG, EE_KIND_TMPL, 1, EE_FLAG_NONE,
        "Fourier Integral", "傅里叶变换积分", "fourier transform continuous integral",
        "F(w)=int(f*e^(-i*w*t),t,-oo,oo)", "int(($0)*exp(-i*w*t),t,-infinity,infinity)", NULL, NULL, 0.0, 0.0,
        { { "f(t)", "expr", "exp(-abs(t))" } }
    },
    {
        EE_CAT_SIG, EE_KIND_TMPL, 2, EE_FLAG_NONE,
        "Causal Convolution", "因果信号卷积积分", "convolution integral causal f*g",
        "y(t)=int(f(u)*g(t-u),u,0,t)", "int(($0)*($1),u,0,t)", NULL, NULL, 0.0, 0.0,
        { { "f(u)", "expr", "exp(-u)" }, { "g(t-u)", "expr", "exp(-2*(t-u))" } }
    },
    {
        EE_CAT_SIG, EE_KIND_TMPL, 1, EE_FLAG_NONE,
        "ODE Solver (desolve)", "常微分方程求解", "ode desolve differential circuit",
        "desolve(ode,t,y)", "desolve($0,t,y)", NULL, NULL, 0.0, 0.0,
        { { "ode", "eq", "y'+2*y=1" } }
    },
    {
        EE_CAT_SIG, EE_KIND_TMPL, 1, EE_FLAG_NONE,
        "Signal Energy", "信号能量积分", "parseval signal energy l2 norm",
        "E=int(abs(f(t))^2,t,-oo,oo)", "int((abs($0))^2,t,-infinity,infinity)", NULL, NULL, 0.0, 0.0,
        { { "f(t)", "expr", "exp(-abs(t))" } }
    },
    {
        EE_CAT_SIG, EE_KIND_TMPL, 1, EE_FLAG_NONE,
        "Group Delay -dphi/dw", "群延迟求导定义", "group delay phase derivative",
        "tg=-diff(phi(w),w)", "-diff($0,w)", NULL, NULL, 0.0, 0.0,
        { { "phi(w)", "rad", "-atan(w)" } }
    },

    /* ==================== 3. Analog Electronics (EE_CAT_ANALOG) ==================== */
    {
        EE_CAT_ANALOG, EE_KIND_EQ, 2, EE_FLAG_POSITIVE_SOL,
        "Thermal Voltage Vt", "热电压 Vt=kT/q", "thermal voltage vt kt/q semiconductor",
        "Vt=kB*T/q", "1.380649e-23*T/1.602176634e-19", NULL, NULL, 0.0, 0.0,
        { { "Vt", "V", "" }, { "T", "K", "300" } }
    },
    {
        EE_CAT_ANALOG, EE_KIND_EQ, 5, EE_FLAG_POSITIVE_SOL,
        "Shockley Diode Eq", "二极管肖克利方程", "diode shockley exponential id vd",
        "Id=Is*(exp(Vd/(n*Vt))-1)", "Is*(exp(Vd/(n*Vt))-1)", NULL, NULL, 0.0, 0.0,
        { { "Id", "A", "" }, { "Is", "A", "1e-12" }, { "Vd", "V", "0.65" }, { "n", "", "1" }, { "Vt", "V", "25.85m" } }
    },
    {
        EE_CAT_ANALOG, EE_KIND_EQ, 4, EE_FLAG_POSITIVE_SOL,
        "Diode Dynamic rd", "二极管微变电阻rd", "diode dynamic resistance rd small signal",
        "rd=n*Vt/Id", "n*Vt/Id", NULL, NULL, 0.0, 0.0,
        { { "rd", "Ohm", "" }, { "n", "", "1" }, { "Vt", "V", "25.85m" }, { "Id", "A", "1m" } }
    },
    {
        EE_CAT_ANALOG, EE_KIND_EQ, 2, EE_FLAG_POSITIVE_SOL,
        "Bridge Rectifier Vo", "桥式整流平均电压", "bridge rectifier full wave avg 0.9",
        "Vo=0.9*V2", "0.9*V2", NULL, NULL, 0.0, 0.0,
        { { "Vo", "V", "" }, { "V2", "Vrms", "12" } }
    },
    {
        EE_CAT_ANALOG, EE_KIND_EQ, 4, EE_FLAG_POSITIVE_SOL | EE_FLAG_E24_HINT,
        "Filter Cap Ripple", "整流电容纹波电压", "rectifier filter capacitor ripple dv",
        "dV=Il/(f*C)", "Il/(f*C)", NULL, NULL, 0.0, 0.0,
        { { "dV", "Vpp", "" }, { "Il", "A", "0.2" }, { "f", "Hz", "100" }, { "C", "F", "2200u" } }
    },
    {
        EE_CAT_ANALOG, EE_KIND_EQ, 5, EE_FLAG_POSITIVE_SOL | EE_FLAG_E24_HINT,
        "Zener Bias Resistor", "稳压管限流电阻", "zener diode regulator series resistor",
        "R=(Vi-Vz)/(Iz+Il)", "(Vi-Vz)/(Iz+Il)", NULL, NULL, 0.0, 0.0,
        { { "R", "Ohm", "" }, { "Vi", "V", "12" }, { "Vz", "V", "5.1" }, { "Iz", "A", "10m" }, { "Il", "A", "20m" } }
    },
    {
        EE_CAT_ANALOG, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "BJT Transcond gm", "三极管跨导 gm", "bjt gm transconductance ic vt",
        "gm=Ic/Vt", "Ic/Vt", NULL, NULL, 0.0, 0.0,
        { { "gm", "S", "" }, { "Ic", "A", "1m" }, { "Vt", "V", "25.85m" } }
    },
    {
        EE_CAT_ANALOG, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "BJT Input r_pi", "三极管输入电阻r_pi", "bjt rpi rbe input resistance beta gm",
        "rpi=beta/gm", "beta/gm", NULL, NULL, 0.0, 0.0,
        { { "rpi", "Ohm", "" }, { "beta", "", "100" }, { "gm", "S", "38.7m" } }
    },
    {
        EE_CAT_ANALOG, EE_KIND_EQ, 5, EE_FLAG_POSITIVE_SOL,
        "BJT rbe (w/ rbb')", "三极管输入电阻rbe", "bjt rbe rbb small signal ie",
        "rbe=rbb+(1+beta)*Vt/Ie", "rbb+(1+beta)*Vt/Ie", NULL, NULL, 0.0, 0.0,
        { { "rbe", "Ohm", "" }, { "rbb", "Ohm", "200" }, { "beta", "", "100" }, { "Vt", "V", "26m" }, { "Ie", "A", "1m" } }
    },
    {
        EE_CAT_ANALOG, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "BJT Early ro", "三极管输出电阻ro", "bjt early voltage output resistance ro",
        "ro=Va/Ic", "Va/Ic", NULL, NULL, 0.0, 0.0,
        { { "ro", "Ohm", "" }, { "Va", "V", "100" }, { "Ic", "A", "1m" } }
    },
    {
        EE_CAT_ANALOG, EE_KIND_EQ, 4, EE_FLAG_NONE,
        "CE Stage Gain Av", "共射放大电压增益", "bjt common emitter gain av gm rc rl",
        "Av=-gm*(Rc*Rl/(Rc+Rl))", "-gm*(Rc*Rl/(Rc+Rl))", NULL, NULL, 0.0, 0.0,
        { { "Av", "V/V", "" }, { "gm", "S", "38.7m" }, { "Rc", "Ohm", "4.7k" }, { "Rl", "Ohm", "4.7k" } }
    },
    {
        EE_CAT_ANALOG, EE_KIND_EQ, 4, EE_FLAG_POSITIVE_SOL,
        "Emitter Follower Ri", "射极跟随器输入电阻", "common collector emitter follower ri",
        "Ri=rpi+(1+beta)*Re", "rpi+(1+beta)*Re", NULL, NULL, 0.0, 0.0,
        { { "Ri", "Ohm", "" }, { "rpi", "Ohm", "2.6k" }, { "beta", "", "100" }, { "Re", "Ohm", "1k" } }
    },
    {
        EE_CAT_ANALOG, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "Miller Capacitance", "密勒效应等效电容", "miller capacitance effect cmu gain",
        "Cm=Cu*(1+Av)", "Cu*(1+Av)", NULL, NULL, 0.0, 0.0,
        { { "Cm", "F", "" }, { "Cu", "F", "2p" }, { "Av", "|Av|", "50" } }
    },
    {
        EE_CAT_ANALOG, EE_KIND_EQ, 4, EE_FLAG_POSITIVE_SOL,
        "BJT Transition fT", "晶体管特征频率fT", "bjt ft unity gain frequency cpi cmu",
        "fT=gm/(2*pi*(Cpi+Cu))", "gm/(2*pi*(Cpi+Cu))", NULL, NULL, 0.0, 0.0,
        { { "fT", "Hz", "" }, { "gm", "S", "40m" }, { "Cpi", "F", "10p" }, { "Cu", "F", "2p" } }
    },
    {
        EE_CAT_ANALOG, EE_KIND_EQ, 4, EE_FLAG_POSITIVE_SOL,
        "MOSFET Sat Current", "MOS管饱和区电流", "mosfet id saturation vgs vth",
        "Id=0.5*kn*(Vgs-Vth)^2", "0.5*kn*(Vgs-Vth)^2", NULL, NULL, 0.0, 0.0,
        { { "Id", "A", "" }, { "kn", "A/V2", "2m" }, { "Vgs", "V", "2.5" }, { "Vth", "V", "1.0" } }
    },
    {
        EE_CAT_ANALOG, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "MOSFET gm (Id,kn)", "MOS管跨导(电流法)", "mosfet gm transconductance sqrt 2 kn id",
        "gm=sqrt(2*kn*Id)", "sqrt(2*kn*Id)", NULL, NULL, 0.0, 0.0,
        { { "gm", "S", "" }, { "kn", "A/V2", "2m" }, { "Id", "A", "1m" } }
    },
    {
        EE_CAT_ANALOG, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "MOSFET gm (Id,Vov)", "MOS管跨导(过驱动法)", "mosfet gm 2*id/vov overdrive",
        "gm=2*Id/Vov", "2*Id/Vov", NULL, NULL, 0.0, 0.0,
        { { "gm", "S", "" }, { "Id", "A", "1m" }, { "Vov", "V", "0.2" } }
    },
    {
        EE_CAT_ANALOG, EE_KIND_EQ, 3, EE_FLAG_E24_HINT,
        "Inverting OpAmp", "反相运放电压增益", "opamp inverting amplifier gain",
        "Av=-Rf/Rin", "-Rf/Rin", NULL, NULL, 0.0, 0.0,
        { { "Av", "V/V", "" }, { "Rf", "Ohm", "100k" }, { "Rin", "Ohm", "10k" } }
    },
    {
        EE_CAT_ANALOG, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL | EE_FLAG_E24_HINT,
        "Non-Inverting OpAmp", "同相运放电压增益", "opamp noninverting amplifier gain",
        "Av=1+Rf/Rg", "1+Rf/Rg", NULL, NULL, 0.0, 0.0,
        { { "Av", "V/V", "" }, { "Rf", "Ohm", "90k" }, { "Rg", "Ohm", "10k" } }
    },
    {
        EE_CAT_ANALOG, EE_KIND_EQ, 5, EE_FLAG_POSITIVE_SOL | EE_FLAG_E24_HINT,
        "Instrumentation Amp", "仪表放大器增益", "instrumentation amplifier ina gain rg",
        "Av=(1+2*R1/Rg)*(R3/R2)", "(1+2*R1/Rg)*(R3/R2)", NULL, NULL, 0.0, 0.0,
        { { "Av", "V/V", "" }, { "R1", "Ohm", "10k" }, { "Rg", "Ohm", "1k" }, { "R2", "Ohm", "10k" }, { "R3", "Ohm", "10k" } }
    },
    {
        EE_CAT_ANALOG, EE_KIND_EQ, 3, EE_FLAG_NONE,
        "Neg Feedback Gain Af", "负反馈闭环增益", "negative feedback closed loop af a beta",
        "Af=A/(1+A*F)", "A/(1+A*F)", NULL, NULL, 0.0, 0.0,
        { { "Af", "", "" }, { "A", "open", "1e5" }, { "F", "beta", "0.1" } }
    },
    {
        EE_CAT_ANALOG, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "OpAmp GBW Bandwidth", "运放增益带宽积", "gbw bandwidth opamp f3db",
        "f3=GBW/Av", "GBW/Av", NULL, NULL, 0.0, 0.0,
        { { "f3", "Hz", "" }, { "GBW", "Hz", "10M" }, { "Av", "V/V", "20" } }
    },
    {
        EE_CAT_ANALOG, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "Slew Rate Full-Pwr", "压摆率满功率带宽", "slew rate full power bandwidth fp sr vp",
        "fp=SR/(2*pi*Vp)", "SR/(2*pi*Vp)", NULL, NULL, 0.0, 0.0,
        { { "fp", "Hz", "" }, { "SR", "V/s", "10M" }, { "Vp", "V", "5" } }
    },
    {
        EE_CAT_ANALOG, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "CMRR (dB)", "共模抑制比CMRR", "cmrr common mode rejection ratio db",
        "CMRR=20*log10(Ad/Ac)", "20*log10(Ad/Ac)", NULL, NULL, 0.0, 0.0,
        { { "CMRR", "dB", "" }, { "Ad", "diff", "1000" }, { "Ac", "cm", "0.05" } }
    },
    {
        EE_CAT_ANALOG, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL | EE_FLAG_E24_HINT | EE_FLAG_PLOT_BODE,
        "RC 1st Low-Pass", "一阶RC低通滤波", "rc lpf lowpass cutoff bode fc",
        "fc=1/(2*pi*R*C)", "1/(2*pi*R*C)",
        "20*log10(1/sqrt(1+(2*pi*x*($1)*($2))^2))",
        "-atan(2*pi*x*($1)*($2))*180/pi",
        10.0, 10000.0,
        { { "fc", "Hz", "" }, { "R", "Ohm", "10k" }, { "C", "F", "10n" } }
    },
    {
        EE_CAT_ANALOG, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL | EE_FLAG_E24_HINT | EE_FLAG_PLOT_BODE,
        "RC 1st High-Pass", "一阶RC高通滤波", "rc hpf highpass cutoff bode fc",
        "fc=1/(2*pi*R*C)", "1/(2*pi*R*C)",
        "20*log10((2*pi*x*($1)*($2))/sqrt(1+(2*pi*x*($1)*($2))^2))",
        "90-atan(2*pi*x*($1)*($2))*180/pi",
        10.0, 10000.0,
        { { "fc", "Hz", "" }, { "R", "Ohm", "10k" }, { "C", "F", "10n" } }
    },
    {
        EE_CAT_ANALOG, EE_KIND_EQ, 5, EE_FLAG_POSITIVE_SOL | EE_FLAG_E24_HINT | EE_FLAG_PLOT_BODE,
        "Sallen-Key 2nd LPF", "Sallen-Key二阶低通", "sallen key 2nd lpf filter f0",
        "f0=1/(2*pi*sqrt(R1*R2*C1*C2))", "1/(2*pi*sqrt(R1*R2*C1*C2))",
        "-10*log10((1-(2*pi*x)^2*($1)*($2)*($3)*($4))^2+(2*pi*x*($4)*(($1)+($2)))^2)",
        NULL, 10.0, 10000.0,
        { { "f0", "Hz", "" }, { "R1", "Ohm", "10k" }, { "R2", "Ohm", "10k" }, { "C1", "F", "22n" }, { "C2", "F", "10n" } }
    },
    {
        EE_CAT_ANALOG, EE_KIND_EQ, 5, EE_FLAG_POSITIVE_SOL,
        "Sallen-Key Q Factor", "Sallen-Key品质因数", "sallen key q factor unity gain",
        "Q=sqrt(R1*R2*C1*C2)/(C2*(R1+R2))", "sqrt(R1*R2*C1*C2)/(C2*(R1+R2))", NULL, NULL, 0.0, 0.0,
        { { "Q", "", "" }, { "R1", "Ohm", "10k" }, { "R2", "Ohm", "10k" }, { "C1", "F", "22n" }, { "C2", "F", "10n" } }
    },
    {
        EE_CAT_ANALOG, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL | EE_FLAG_E24_HINT,
        "Wien Bridge Osc", "文氏电桥振荡频率", "wien bridge oscillator sine rc",
        "f0=1/(2*pi*R*C)", "1/(2*pi*R*C)", NULL, NULL, 0.0, 0.0,
        { { "f0", "Hz", "" }, { "R", "Ohm", "10k" }, { "C", "F", "10n" } }
    },
    {
        EE_CAT_ANALOG, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "Class-B OCL Max P", "乙类功放最大输出功率", "class b ocl push pull power pom",
        "Pom=Vcc^2/(2*Rl)", "Vcc^2/(2*Rl)", NULL, NULL, 0.0, 0.0,
        { { "Pom", "W", "" }, { "Vcc", "V", "12" }, { "Rl", "Ohm", "8" } }
    },
    {
        EE_CAT_ANALOG, EE_KIND_EQ, 4, EE_FLAG_POSITIVE_SOL,
        "Thermal Noise Vrms", "电阻热噪声电压", "johnson nyquist thermal noise",
        "Vn=sqrt(4*kB*T*R*B)", "sqrt(4*1.380649e-23*T*R*B)", NULL, NULL, 0.0, 0.0,
        { { "Vn", "V", "" }, { "T", "K", "300" }, { "R", "Ohm", "10k" }, { "B", "Hz", "20k" } }
    },
    {
        EE_CAT_ANALOG, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "Shot Noise Irms", "散粒噪声电流", "shot noise diode current bandwidth",
        "In=sqrt(2*q*Id*B)", "sqrt(2*1.602176634e-19*Id*B)", NULL, NULL, 0.0, 0.0,
        { { "In", "A", "" }, { "Id", "A", "1m" }, { "B", "Hz", "1M" } }
    },
    {
        EE_CAT_ANALOG, EE_KIND_EQ, 4, EE_FLAG_NONE,
        "Junction Temp Tj", "器件结温与热阻", "thermal junction temp rja power",
        "Tj=Ta+P*Rja", "Ta+P*Rja", NULL, NULL, 0.0, 0.0,
        { { "Tj", "C", "" }, { "Ta", "C", "25" }, { "P", "W", "1.5" }, { "Rja", "C/W", "40" } }
    },

    /* ==================== 4. High-Frequency & Microwave (EE_CAT_RF) ==================== */
    {
        EE_CAT_RF, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL | EE_FLAG_E24_HINT,
        "LC Resonance Freq", "LC谐振频率f0", "lc resonance tank freq f0",
        "f0=1/(2*pi*sqrt(L*C))", "1/(2*pi*sqrt(L*C))", NULL, NULL, 0.0, 0.0,
        { { "f0", "Hz", "" }, { "L", "H", "1u" }, { "C", "F", "100p" } }
    },
    {
        EE_CAT_RF, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "Tank Char Imped rho", "谐振回路特性阻抗", "tank characteristic impedance sqrt(l/c)",
        "rho=sqrt(L/C)", "sqrt(L/C)", NULL, NULL, 0.0, 0.0,
        { { "rho", "Ohm", "" }, { "L", "H", "1u" }, { "C", "F", "100p" } }
    },
    {
        EE_CAT_RF, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "Parallel Tank Rp", "并联谐振等效阻抗", "parallel resonant resistance q2 r",
        "Rp=Q^2*r", "Q^2*r", NULL, NULL, 0.0, 0.0,
        { { "Rp", "Ohm", "" }, { "Q", "", "50" }, { "r", "Ohm", "2" } }
    },
    {
        EE_CAT_RF, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL | EE_FLAG_PLOT_BAND,
        "Tank Q & Bandwidth", "谐振Q值与3dB带宽", "q factor bandwidth bw resonance",
        "BW=f0/Q", "f0/Q",
        "-10*log10(1+(($2)*(x/($1)-($1)/x))^2)", NULL, 1e6, 20e6,
        { { "BW", "Hz", "" }, { "f0", "Hz", "10M" }, { "Q", "", "10" } }
    },
    {
        EE_CAT_RF, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "Tap Imped Transform", "抽头接入系数折合", "tapped tank impedance transform p^2",
        "Rp=R/p^2", "R/p^2", NULL, NULL, 0.0, 0.0,
        { { "Rp", "Ohm", "" }, { "R", "Ohm", "50" }, { "p", "ratio", "0.25" } }
    },
    {
        EE_CAT_RF, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL | EE_FLAG_E24_HINT,
        "Colpitts Equiv Cap", "考毕兹串联等效电容", "colpitts oscillator series cap c1 c2",
        "Cs=(C1*C2)/(C1+C2)", "(C1*C2)/(C1+C2)", NULL, NULL, 0.0, 0.0,
        { { "Cs", "F", "" }, { "C1", "F", "100p" }, { "C2", "F", "220p" } }
    },
    {
        EE_CAT_RF, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "L-Match Network Q", "L型阻抗匹配Q值", "l match matching network q rh rl",
        "Q=sqrt(Rh/Rl-1)", "sqrt(Rh/Rl-1)", NULL, NULL, 0.0, 0.0,
        { { "Q", "", "" }, { "Rh", "Ohm", "200" }, { "Rl", "Ohm", "50" } }
    },
    {
        EE_CAT_RF, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "L-Match Series Xs", "L型匹配串联电抗", "l match series reactance xs q rl",
        "Xs=Q*Rl", "Q*Rl", NULL, NULL, 0.0, 0.0,
        { { "Xs", "Ohm", "" }, { "Q", "", "1.732" }, { "Rl", "Ohm", "50" } }
    },
    {
        EE_CAT_RF, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "L-Match Shunt Xp", "L型匹配并联电抗", "l match parallel shunt reactance xp",
        "Xp=Rh/Q", "Rh/Q", NULL, NULL, 0.0, 0.0,
        { { "Xp", "Ohm", "" }, { "Rh", "Ohm", "200" }, { "Q", "", "1.732" } }
    },
    {
        EE_CAT_RF, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "Quarter-Wave Z0", "四分之一波长变换", "quarter wave lambda/4 transformer z0",
        "Z0=sqrt(Zs*Zl)", "sqrt(Zs*Zl)", NULL, NULL, 0.0, 0.0,
        { { "Z0", "Ohm", "" }, { "Zs", "Ohm", "50" }, { "Zl", "Ohm", "100" } }
    },
    {
        EE_CAT_RF, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "Guided Wavelength", "介质波导波长", "wavelength lambda er dielectric",
        "lam=c0/(f*sqrt(er))", "2.99792458e8/(f*sqrt(er))", NULL, NULL, 0.0, 0.0,
        { { "lam", "m", "" }, { "f", "Hz", "2.4G" }, { "er", "", "4.4" } }
    },
    {
        EE_CAT_RF, EE_KIND_EQ, 2, EE_FLAG_POSITIVE_SOL,
        "Phase Velocity vp", "电磁波相速 vp", "phase velocity dielectric er c0",
        "vp=c0/sqrt(er)", "2.99792458e8/sqrt(er)", NULL, NULL, 0.0, 0.0,
        { { "vp", "m/s", "" }, { "er", "", "4.4" } }
    },
    {
        EE_CAT_RF, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "Electrical Length", "传输线电长度(度)", "electrical length theta deg lambda",
        "th=360*l/lam", "360*l/lam", NULL, NULL, 0.0, 0.0,
        { { "th", "deg", "" }, { "l", "m", "15m" }, { "lam", "m", "60m" } }
    },
    {
        EE_CAT_RF, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "Lossless T-Line Z0", "无耗线特性阻抗", "transmission line z0 sqrt l0/c0",
        "Z0=sqrt(L0/C0)", "sqrt(L0/C0)", NULL, NULL, 0.0, 0.0,
        { { "Z0", "Ohm", "" }, { "L0", "H/m", "250n" }, { "C0", "F/m", "100p" } }
    },
    {
        EE_CAT_RF, EE_KIND_EQ, 3, EE_FLAG_NONE,
        "Reflection Coeff", "反射系数Gamma", "smith reflection gamma zl z0",
        "G=(Zl-Z0)/(Zl+Z0)", "(Zl-Z0)/(Zl+Z0)", NULL, NULL, 0.0, 0.0,
        { { "G", "", "" }, { "Zl", "Ohm", "75+25j" }, { "Z0", "Ohm", "50" } }
    },
    {
        EE_CAT_RF, EE_KIND_EQ, 2, EE_FLAG_POSITIVE_SOL,
        "VSWR from |Gamma|", "驻波比VSWR", "vswr swr gamma standing wave",
        "SWR=(1+g)/(1-g)", "(1+g)/(1-g)", NULL, NULL, 0.0, 0.0,
        { { "SWR", "", "" }, { "g", "|G|", "0.2" } }
    },
    {
        EE_CAT_RF, EE_KIND_EQ, 2, EE_FLAG_POSITIVE_SOL,
        "Return Loss (dB)", "回波损耗 RL", "return loss rl s11 db gamma",
        "RL=-20*log10(g)", "-20*log10(g)", NULL, NULL, 0.0, 0.0,
        { { "RL", "dB", "" }, { "g", "|G|", "0.1" } }
    },
    {
        EE_CAT_RF, EE_KIND_EQ, 2, EE_FLAG_POSITIVE_SOL,
        "Mismatch Loss (dB)", "失配损耗 ML", "mismatch loss reflection db gamma",
        "ML=-10*log10(1-g^2)", "-10*log10(1-g^2)", NULL, NULL, 0.0, 0.0,
        { { "ML", "dB", "" }, { "g", "|G|", "0.2" } }
    },
    {
        EE_CAT_RF, EE_KIND_EQ, 4, EE_FLAG_NONE,
        "T-Line Input Zin", "无耗线输入阻抗Zin", "transmission line zin length stub",
        "Zin=Z0*(Zl+i*Z0*tan(2*pi*l))/(Z0+i*Zl*tan(2*pi*l))",
        "Z0*(Zl+i*Z0*tan(2*pi*l))/(Z0+i*Zl*tan(2*pi*l))", NULL, NULL, 0.0, 0.0,
        { { "Zin", "Ohm", "" }, { "Zl", "Ohm", "100" }, { "Z0", "Ohm", "50" }, { "l", "lam", "0.125" } }
    },
    {
        EE_CAT_RF, EE_KIND_EQ, 4, EE_FLAG_POSITIVE_SOL,
        "Coax Line Z0", "同轴线特性阻抗", "coaxial cable z0 60/sqrt(er) ln(D/d)",
        "Z0=(60/sqrt(er))*ln(D/d)", "(60/sqrt(er))*ln(D/d)", NULL, NULL, 0.0, 0.0,
        { { "Z0", "Ohm", "" }, { "er", "", "2.25" }, { "D", "mm", "3.5" }, { "d", "mm", "1.0" } }
    },
    {
        EE_CAT_RF, EE_KIND_EQ, 4, EE_FLAG_POSITIVE_SOL,
        "Microstrip Eff er", "微带线有效介电常数", "microstrip effective permittivity ee w h",
        "ee=(er+1)/2+(er-1)/(2*sqrt(1+12*h/w))",
        "(er+1)/2+(er-1)/(2*sqrt(1+12*h/w))", NULL, NULL, 0.0, 0.0,
        { { "ee", "", "" }, { "er", "", "4.4" }, { "w", "mm", "3.0" }, { "h", "mm", "1.6" } }
    },
    {
        EE_CAT_RF, EE_KIND_EQ, 2, EE_FLAG_POSITIVE_SOL,
        "AM Modulation Eff", "AM调幅发射效率", "am modulation efficiency index m",
        "eta=m^2/(2+m^2)", "m^2/(2+m^2)", NULL, NULL, 0.0, 0.0,
        { { "eta", "", "" }, { "m", "idx", "0.8" } }
    },
    {
        EE_CAT_RF, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "FM Carson Bandwidth", "FM卡森带宽公式", "fm carson bandwidth deviation df fm",
        "BW=2*(df+fm)", "2*(df+fm)", NULL, NULL, 0.0, 0.0,
        { { "BW", "Hz", "" }, { "df", "Hz", "75k" }, { "fm", "Hz", "15k" } }
    },
    {
        EE_CAT_RF, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "FM Modulation Index", "FM调频指数mf", "fm modulation index beta df fm",
        "mf=df/fm", "df/fm", NULL, NULL, 0.0, 0.0,
        { { "mf", "", "" }, { "df", "Hz", "75k" }, { "fm", "Hz", "15k" } }
    },
    {
        EE_CAT_RF, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "Superhet Image Freq", "超外差镜像频率", "superheterodyne mixer image freq rf if",
        "fim=frf+2*fif", "frf+2*fif", NULL, NULL, 0.0, 0.0,
        { { "fim", "Hz", "" }, { "frf", "Hz", "100M" }, { "fif", "Hz", "10.7M" } }
    },
    {
        EE_CAT_RF, EE_KIND_EQ, 3, EE_FLAG_NONE,
        "Third-Order IIP3", "三阶交调截点IIP3", "iip3 intermodulation linearity imd3",
        "IIP3=Pin+dP/2", "Pin+dP/2", NULL, NULL, 0.0, 0.0,
        { { "IIP3", "dBm", "" }, { "Pin", "dBm", "-20" }, { "dP", "dBc", "60" } }
    },
    {
        EE_CAT_RF, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "Free-Space Path Loss", "自由空间路损FSPL", "fspl friis path loss antenna",
        "L=20*log10(d)+20*log10(f)-147.55", "20*log10(d)+20*log10(f)-147.5522", NULL, NULL, 0.0, 0.0,
        { { "L", "dB", "" }, { "d", "m", "100" }, { "f", "Hz", "2.4G" } }
    },
    {
        EE_CAT_RF, EE_KIND_EQ, 5, EE_FLAG_NONE,
        "Friis Link Budget", "弗里斯链路接收功率", "friis link budget pr pt gt gr fspl",
        "Pr=Pt+Gt+Gr-Lfs", "Pt+Gt+Gr-Lfs", NULL, NULL, 0.0, 0.0,
        { { "Pr", "dBm", "" }, { "Pt", "dBm", "20" }, { "Gt", "dBi", "3" }, { "Gr", "dBi", "3" }, { "Lfs", "dB", "80" } }
    },
    {
        EE_CAT_RF, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "Antenna Eff Area Ae", "天线有效接收口径", "antenna effective aperture area gain lambda",
        "Ae=G*lam^2/(4*pi)", "G*lam^2/(4*pi)", NULL, NULL, 0.0, 0.0,
        { { "Ae", "m2", "" }, { "G", "lin", "10" }, { "lam", "m", "0.125" } }
    },
    {
        EE_CAT_RF, EE_KIND_EQ, 4, EE_FLAG_POSITIVE_SOL,
        "Friis Noise Factor", "级联噪声系数Friis", "friis cascade noise factor nf lna",
        "F=F1+(F2-1)/G1", "F1+(F2-1)/G1", NULL, NULL, 0.0, 0.0,
        { { "F", "lin", "" }, { "F1", "lin", "1.5" }, { "F2", "lin", "4" }, { "G1", "lin", "20" } }
    },
    {
        EE_CAT_RF, EE_KIND_EQ, 2, EE_FLAG_POSITIVE_SOL,
        "Noise Temp Te (K)", "等效噪声温度Te", "noise temperature te nf db 290",
        "Te=290*(10^(NF/10)-1)", "290*(10^(NF/10)-1)", NULL, NULL, 0.0, 0.0,
        { { "Te", "K", "" }, { "NF", "dB", "3" } }
    },
    {
        EE_CAT_RF, EE_KIND_EQ, 4, EE_FLAG_NONE,
        "Rx Sensitivity (dBm)", "接收机灵敏度MDS", "receiver sensitivity noise floor mds nf snr",
        "S=-174+10*log10(B)+NF+SNR", "-174+10*log10(B)+NF+SNR", NULL, NULL, 0.0, 0.0,
        { { "S", "dBm", "" }, { "B", "Hz", "200k" }, { "NF", "dB", "5" }, { "SNR", "dB", "10" } }
    },
    {
        EE_CAT_RF, EE_KIND_EQ, 2, EE_FLAG_POSITIVE_SOL,
        "dBm <-> Power (W)", "dBm与功率瓦互转", "dbm watt power mw rf",
        "Pdbm=10*log10(P*1000)", "10*log10(P*1000)", NULL, NULL, 0.0, 0.0,
        { { "Pdbm", "dBm", "" }, { "P", "W", "10m" } }
    },
    {
        EE_CAT_RF, EE_KIND_EQ, 2, EE_FLAG_POSITIVE_SOL,
        "dBm to 50ohm Vrms", "dBm转50欧有效电压", "dbm vrms 50 ohm rf voltage",
        "V=sqrt(50*10^((P-30)/10))", "sqrt(50*10^((P-30)/10))", NULL, NULL, 0.0, 0.0,
        { { "V", "Vrms", "" }, { "P", "dBm", "0" } }
    },
    {
        EE_CAT_RF, EE_KIND_EQ, 2, EE_FLAG_POSITIVE_SOL,
        "Copper Skin Depth", "铜导体趋肤深度", "skin depth copper rf conductor",
        "d=1/sqrt(pi*f*mu0*sigma)", "1/sqrt(pi*f*4*pi*1e-7*5.8e7)", NULL, NULL, 0.0, 0.0,
        { { "d", "m", "" }, { "f", "Hz", "100M" } }
    },

    /* ==================== 5. Automatic Control Theory (EE_CAT_CTRL) ==================== */
    {
        EE_CAT_CTRL, EE_KIND_EQ, 2, EE_FLAG_POSITIVE_SOL,
        "1st-Order ts (2%)", "一阶系统调节时间2%", "first order settling time 4T",
        "ts=4*T", "4*T", NULL, NULL, 0.0, 0.0,
        { { "ts", "s", "" }, { "T", "s", "0.5" } }
    },
    {
        EE_CAT_CTRL, EE_KIND_EQ, 2, EE_FLAG_POSITIVE_SOL,
        "1st-Order ts (5%)", "一阶系统调节时间5%", "first order settling time 3T",
        "ts=3*T", "3*T", NULL, NULL, 0.0, 0.0,
        { { "ts", "s", "" }, { "T", "s", "0.5" } }
    },
    {
        EE_CAT_CTRL, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL | EE_FLAG_PLOT_TIME,
        "2nd-Order Damped wd", "二阶阻尼振荡频率wd", "second order damped wd wn zeta step",
        "wd=wn*sqrt(1-z^2)", "wn*sqrt(1-z^2)",
        "1-(exp(-($2)*($1)*x)/sqrt(1-($2)^2))*sin(($1)*sqrt(1-($2)^2)*x+acos($2))",
        NULL, 0.0, 2.0,
        { { "wd", "rad/s", "" }, { "wn", "rad/s", "10" }, { "z", "zeta", "0.3" } }
    },
    {
        EE_CAT_CTRL, EE_KIND_EQ, 2, EE_FLAG_POSITIVE_SOL,
        "Overshoot Mp (%)", "二阶超调量Mp%", "overshoot mp percent zeta damping",
        "Mp=100*exp(-pi*z/sqrt(1-z^2))", "100*exp(-pi*z/sqrt(1-z^2))", NULL, NULL, 0.0, 0.0,
        { { "Mp", "%", "" }, { "z", "zeta", "0.5" } }
    },
    {
        EE_CAT_CTRL, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "Rise Time tr", "二阶上升时间tr", "rise time tr wn zeta pi acos",
        "tr=(pi-acos(z))/(wn*sqrt(1-z^2))", "(pi-acos(z))/(wn*sqrt(1-z^2))", NULL, NULL, 0.0, 0.0,
        { { "tr", "s", "" }, { "wn", "rad/s", "10" }, { "z", "zeta", "0.5" } }
    },
    {
        EE_CAT_CTRL, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "Peak Time tp", "二阶峰值时间tp", "peak time tp wn zeta",
        "tp=pi/(wn*sqrt(1-z^2))", "pi/(wn*sqrt(1-z^2))", NULL, NULL, 0.0, 0.0,
        { { "tp", "s", "" }, { "wn", "rad/s", "10" }, { "z", "zeta", "0.5" } }
    },
    {
        EE_CAT_CTRL, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "Settling Time 2%", "二阶调节时间ts(2%)", "settling time ts 2% 4/(z*wn)",
        "ts=4/(z*wn)", "4/(z*wn)", NULL, NULL, 0.0, 0.0,
        { { "ts", "s", "" }, { "z", "zeta", "0.707" }, { "wn", "rad/s", "10" } }
    },
    {
        EE_CAT_CTRL, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "Settling Time 5%", "二阶调节时间ts(5%)", "settling time ts 5% 3/(z*wn)",
        "ts=3/(z*wn)", "3/(z*wn)", NULL, NULL, 0.0, 0.0,
        { { "ts", "s", "" }, { "z", "zeta", "0.707" }, { "wn", "rad/s", "10" } }
    },
    {
        EE_CAT_CTRL, EE_KIND_EQ, 2, EE_FLAG_POSITIVE_SOL,
        "Step SS Error (Kp)", "阶跃稳态误差(Kp)", "steady state error step position kp",
        "ess=1/(1+Kp)", "1/(1+Kp)", NULL, NULL, 0.0, 0.0,
        { { "ess", "", "" }, { "Kp", "", "19" } }
    },
    {
        EE_CAT_CTRL, EE_KIND_EQ, 2, EE_FLAG_POSITIVE_SOL,
        "Ramp SS Error (Kv)", "斜坡稳态误差(Kv)", "steady state error ramp velocity kv",
        "ess=1/Kv", "1/Kv", NULL, NULL, 0.0, 0.0,
        { { "ess", "", "" }, { "Kv", "1/s", "10" } }
    },
    {
        EE_CAT_CTRL, EE_KIND_EQ, 2, EE_FLAG_POSITIVE_SOL,
        "Accel SS Error (Ka)", "抛物线稳态误差(Ka)", "steady state error acceleration ka",
        "ess=1/Ka", "1/Ka", NULL, NULL, 0.0, 0.0,
        { { "ess", "", "" }, { "Ka", "1/s2", "5" } }
    },
    {
        EE_CAT_CTRL, EE_KIND_EQ, 4, EE_FLAG_NONE,
        "Root Locus Centroid", "根轨迹渐近线交点", "root locus asymptote centroid sigma",
        "sa=(sp-sz)/d", "(sp-sz)/d", NULL, NULL, 0.0, 0.0,
        { { "sa", "", "" }, { "sp", "sum p", "-6" }, { "sz", "sum z", "-1" }, { "d", "n-m", "2" } }
    },
    {
        EE_CAT_CTRL, EE_KIND_EQ, 3, EE_FLAG_NONE,
        "Root Locus Angle", "根轨迹渐近线倾角", "root locus asymptote angle deg",
        "phi=(2*k+1)*180/d", "(2*k+1)*180/d", NULL, NULL, 0.0, 0.0,
        { { "phi", "deg", "" }, { "k", "0,1..", "0" }, { "d", "n-m", "3" } }
    },
    {
        EE_CAT_CTRL, EE_KIND_EQ, 4, EE_FLAG_POSITIVE_SOL,
        "3rd Routh Crit K", "三阶劳斯稳定临界值", "routh hurwitz stability criterion 3rd order",
        "a3=a1*a2/a0", "a1*a2/a0", NULL, NULL, 0.0, 0.0,
        { { "a3", "max", "" }, { "a0", "s3", "1" }, { "a1", "s2", "3" }, { "a2", "s1", "2" } }
    },
    {
        EE_CAT_CTRL, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "Resonant Freq wr", "二阶谐振频率wr", "resonant frequency wr wn zeta",
        "wr=wn*sqrt(1-2*z^2)", "wn*sqrt(1-2*z^2)", NULL, NULL, 0.0, 0.0,
        { { "wr", "rad/s", "" }, { "wn", "rad/s", "10" }, { "z", "zeta", "0.4" } }
    },
    {
        EE_CAT_CTRL, EE_KIND_EQ, 2, EE_FLAG_POSITIVE_SOL,
        "Resonant Peak Mr", "二阶谐振峰值Mr", "resonant peak mr frequency zeta",
        "Mr=1/(2*z*sqrt(1-z^2))", "1/(2*z*sqrt(1-z^2))", NULL, NULL, 0.0, 0.0,
        { { "Mr", "", "" }, { "z", "zeta", "0.4" } }
    },
    {
        EE_CAT_CTRL, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "Closed-Loop BW wb", "二阶闭环截止带宽wb", "closed loop bandwidth wb wn zeta",
        "wb=wn*sqrt(1-2*z^2+sqrt(4*z^4-4*z^2+2))",
        "wn*sqrt(1-2*z^2+sqrt(4*z^4-4*z^2+2))", NULL, NULL, 0.0, 0.0,
        { { "wb", "rad/s", "" }, { "wn", "rad/s", "10" }, { "z", "zeta", "0.707" } }
    },
    {
        EE_CAT_CTRL, EE_KIND_EQ, 2, EE_FLAG_POSITIVE_SOL,
        "2nd Phase Margin PM", "二阶精确相角裕度", "phase margin pm gamma zeta exact",
        "PM=atan(2*z/sqrt(sqrt(1+4*z^4)-2*z^2))*180/pi",
        "atan(2*z/sqrt(sqrt(1+4*z^4)-2*z^2))*180/pi", NULL, NULL, 0.0, 0.0,
        { { "PM", "deg", "" }, { "z", "zeta", "0.5" } }
    },
    {
        EE_CAT_CTRL, EE_KIND_EQ, 2, EE_FLAG_POSITIVE_SOL,
        "Lead Comp Max Phase", "超前校正最大相角", "lead compensator phase alpha pm",
        "pm=asin((a-1)/(a+1))*180/pi", "asin((a-1)/(a+1))*180/pi", NULL, NULL, 0.0, 0.0,
        { { "pm", "deg", "" }, { "a", "alpha", "4" } }
    },
    {
        EE_CAT_CTRL, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "Lead Comp Freq wm", "超前校正中心频率wm", "lead compensator wm T alpha",
        "wm=1/(T*sqrt(a))", "1/(T*sqrt(a))", NULL, NULL, 0.0, 0.0,
        { { "wm", "rad/s", "" }, { "T", "s", "0.1" }, { "a", "alpha", "4" } }
    },
    {
        EE_CAT_CTRL, EE_KIND_EQ, 2, EE_FLAG_NONE,
        "Lead Gain at wm", "超前校正中心增益dB", "lead compensator magnitude gain db",
        "L=10*log10(a)", "10*log10(a)", NULL, NULL, 0.0, 0.0,
        { { "L", "dB", "" }, { "a", "alpha", "4" } }
    },
    {
        EE_CAT_CTRL, EE_KIND_TMPL, 2, EE_FLAG_NONE,
        "Closed-Loop G/(1+GH)", "闭环传递函数化简", "closed loop transfer function feedback",
        "T(s)=G/(1+G*H)", "normal(($0)/(1+($0)*($1)))", NULL, NULL, 0.0, 0.0,
        { { "G(s)", "tf", "1/(s*(s+2))" }, { "H(s)", "fb", "1" } }
    },
    {
        EE_CAT_CTRL, EE_KIND_TMPL, 1, EE_FLAG_NONE,
        "Poles / Zeros", "系统零极点求解", "poles zeros roots czeros stability",
        "czeros(poly(s),s)", "approx(czeros($0,s))", NULL, NULL, 0.0, 0.0,
        { { "P(s)", "poly", "s^2+2*s+5" } }
    },
    {
        EE_CAT_CTRL, EE_KIND_TMPL, 3, EE_FLAG_NONE,
        "PID Transfer Func", "PID控制器传递函数", "pid controller transfer function kp ti td",
        "C(s)=Kp*(1+1/(Ti*s)+Td*s)", "normal(($0)*(1+1/(($1)*s)+($2)*s))", NULL, NULL, 0.0, 0.0,
        { { "Kp", "", "2" }, { "Ti", "s", "0.5" }, { "Td", "s", "0.1" } }
    },
    {
        EE_CAT_CTRL, EE_KIND_TMPL, 1, EE_FLAG_NONE,
        "Final Value Theorem", "终值定理稳态值", "final value steady state limit",
        "y(oo)=limit(s*Y(s),s,0)", "limit(s*($0),s,0)", NULL, NULL, 0.0, 0.0,
        { { "Y(s)", "expr", "1/(s*(s+2))" } }
    },
    {
        EE_CAT_CTRL, EE_KIND_TMPL, 1, EE_FLAG_NONE,
        "Initial Value Thm", "初值定理初始值", "initial value theorem limit infinity",
        "y(0+)=limit(s*Y(s),s,oo)", "limit(s*($0),s,infinity)", NULL, NULL, 0.0, 0.0,
        { { "Y(s)", "expr", "1/(s+2)" } }
    },
    {
        EE_CAT_CTRL, EE_KIND_TMPL, 3, EE_FLAG_NONE,
        "State-Space G(s)", "状态空间转传函", "state space transfer function c*(si-a)^-1*b",
        "G(s)=C*(s*I-A)^-1*B", "normal(($2)*inv(s*idn(size($0))-($0))*($1))", NULL, NULL, 0.0, 0.0,
        { { "A", "mat", "[[0,1],[-2,-3]]" }, { "B", "vec", "[[0],[1]]" }, { "C", "row", "[[1,0]]" } }
    },

    /* ==================== 6. Digital Signal Processing (EE_CAT_DSP) ==================== */
    {
        EE_CAT_DSP, EE_KIND_EQ, 2, EE_FLAG_POSITIVE_SOL,
        "Sampling Period Ts", "采样周期 Ts=1/fs", "sampling period ts fs",
        "Ts=1/fs", "1/fs", NULL, NULL, 0.0, 0.0,
        { { "Ts", "s", "" }, { "fs", "Hz", "48k" } }
    },
    {
        EE_CAT_DSP, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "FFT Freq Resolution", "FFT频率分辨率df", "fft bin resolution df fs n",
        "df=fs/N", "fs/N", NULL, NULL, 0.0, 0.0,
        { { "df", "Hz", "" }, { "fs", "Hz", "48k" }, { "N", "pts", "1024" } }
    },
    {
        EE_CAT_DSP, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "FFT Record Length", "FFT观测时间窗长", "fft window duration time record n fs",
        "Tw=N/fs", "N/fs", NULL, NULL, 0.0, 0.0,
        { { "Tw", "s", "" }, { "N", "pts", "1024" }, { "fs", "Hz", "48k" } }
    },
    {
        EE_CAT_DSP, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "Digital Ang Freq w", "数字角频率w", "digital angular frequency omega fs",
        "w=2*pi*f/fs", "2*pi*f/fs", NULL, NULL, 0.0, 0.0,
        { { "w", "rad", "" }, { "f", "Hz", "1k" }, { "fs", "Hz", "8k" } }
    },
    {
        EE_CAT_DSP, EE_KIND_EQ, 4, EE_FLAG_POSITIVE_SOL,
        "DFT Bin k -> Freq", "DFT第k谱线对应频率", "dft fft bin index frequency k fs n",
        "f=k*fs/N", "k*fs/N", NULL, NULL, 0.0, 0.0,
        { { "f", "Hz", "" }, { "k", "bin", "64" }, { "fs", "Hz", "48k" }, { "N", "pts", "1024" } }
    },
    {
        EE_CAT_DSP, EE_KIND_EQ, 2, EE_FLAG_POSITIVE_SOL,
        "Radix-2 FFT Mults", "基2-FFT复数乘法次数", "fft complexity multiplications n/2 log2 n",
        "M=(N/2)*ln(N)/ln(2)", "(N/2)*ln(N)/ln(2)", NULL, NULL, 0.0, 0.0,
        { { "M", "ops", "" }, { "N", "pts", "1024" } }
    },
    {
        EE_CAT_DSP, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "Linear Conv Length", "线性卷积无混叠长度", "linear circular convolution length n1+n2-1",
        "L=N1+N2-1", "N1+N2-1", NULL, NULL, 0.0, 0.0,
        { { "L", "pts", "" }, { "N1", "len", "64" }, { "N2", "len", "33" } }
    },
    {
        EE_CAT_DSP, EE_KIND_EQ, 2, EE_FLAG_POSITIVE_SOL,
        "ADC SQNR & ENOB", "ADC量化信噪比SQNR", "adc sqnr snr enob bits quantize",
        "SNR=6.02*N+1.76", "6.02*N+1.76", NULL, NULL, 0.0, 0.0,
        { { "SNR", "dB", "" }, { "N", "bits", "12" } }
    },
    {
        EE_CAT_DSP, EE_KIND_EQ, 2, EE_FLAG_POSITIVE_SOL,
        "Oversampling Gain", "过采样信噪比增益", "oversampling processing gain osr snr db",
        "dSNR=10*log10(OSR)", "10*log10(OSR)", NULL, NULL, 0.0, 0.0,
        { { "dSNR", "dB", "" }, { "OSR", "ratio", "16" } }
    },
    {
        EE_CAT_DSP, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "ADC LSB Step Size", "ADC量化步长LSB", "adc lsb resolution step vref bits",
        "Q=Vref/2^N", "Vref/2^N", NULL, NULL, 0.0, 0.0,
        { { "Q", "V", "" }, { "Vref", "V", "3.3" }, { "N", "bits", "12" } }
    },
    {
        EE_CAT_DSP, EE_KIND_EQ, 2, EE_FLAG_POSITIVE_SOL,
        "Quant Noise RMS", "均匀量化噪声均方根", "quantization noise rms q/sqrt(12)",
        "erms=Q/sqrt(12)", "Q/sqrt(12)", NULL, NULL, 0.0, 0.0,
        { { "erms", "V", "" }, { "Q", "V", "806u" } }
    },
    {
        EE_CAT_DSP, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "Clock Jitter SNR", "时钟抖动极限信噪比", "adc aperture jitter snr clock fin tj",
        "SNR=-20*log10(2*pi*fin*tj)", "-20*log10(2*pi*fin*tj)", NULL, NULL, 0.0, 0.0,
        { { "SNR", "dB", "" }, { "fin", "Hz", "10M" }, { "tj", "s", "1p" } }
    },
    {
        EE_CAT_DSP, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "Bilinear Prewarp", "双线性频率预畸变", "bilinear transform prewarp iir",
        "W=(2/T)*tan(w/2)", "(2/T)*tan(w/2)", NULL, NULL, 0.0, 0.0,
        { { "W", "rad/s", "" }, { "T", "s", "1m" }, { "w", "rad", "0.5" } }
    },
    {
        EE_CAT_DSP, EE_KIND_EQ, 5, EE_FLAG_POSITIVE_SOL,
        "Butterworth Order N", "巴特沃斯低通阶数", "butterworth iir filter order ap as wp ws",
        "N=log10((10^(0.1*As)-1)/(10^(0.1*Ap)-1))/(2*log10(ws/wp))",
        "log10((10^(0.1*As)-1)/(10^(0.1*Ap)-1))/(2*log10(ws/wp))", NULL, NULL, 0.0, 0.0,
        { { "N", "ord", "" }, { "Ap", "dB", "1" }, { "As", "dB", "40" }, { "wp", "Hz", "1k" }, { "ws", "Hz", "4k" } }
    },
    {
        EE_CAT_DSP, EE_KIND_EQ, 4, EE_FLAG_NONE | EE_FLAG_PLOT_BUTTER,
        "Butterworth |H| dB", "巴特沃斯幅频响应", "butterworth magnitude db response lpf",
        "GdB=-10*log10(1+(f/fc)^(2*N))", "-10*log10(1+(f/fc)^(2*N))",
        "-10*log10(1+(x/($2))^(2*($3)))", NULL, 50.0, 3000.0,
        { { "GdB", "dB", "" }, { "f", "Hz", "2k" }, { "fc", "Hz", "1k" }, { "N", "ord", "4" } }
    },
    {
        EE_CAT_DSP, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "FIR Group Delay", "FIR线性相位群延迟", "fir group delay taps linear phase",
        "gd=(N-1)/(2*fs)", "(N-1)/(2*fs)", NULL, NULL, 0.0, 0.0,
        { { "gd", "s", "" }, { "N", "taps", "65" }, { "fs", "Hz", "48k" } }
    },
    {
        EE_CAT_DSP, EE_KIND_EQ, 2, EE_FLAG_POSITIVE_SOL,
        "Hamming Window N", "汉明窗FIR阶数估算", "hamming window fir transition width order",
        "N=6.6*pi/dw", "6.6*pi/dw", NULL, NULL, 0.0, 0.0,
        { { "N", "taps", "" }, { "dw", "rad", "0.2" } }
    },
    {
        EE_CAT_DSP, EE_KIND_EQ, 2, EE_FLAG_POSITIVE_SOL,
        "Blackman Window N", "布莱克曼窗FIR阶数", "blackman window fir transition width order",
        "N=11*pi/dw", "11*pi/dw", NULL, NULL, 0.0, 0.0,
        { { "N", "taps", "" }, { "dw", "rad", "0.2" } }
    },
    {
        EE_CAT_DSP, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "Kaiser Filter Order", "Kaiser窗阶数估算", "kaiser fir order stopband as dw",
        "N=(As-7.95)/(2.285*dw)", "(As-7.95)/(2.285*dw)", NULL, NULL, 0.0, 0.0,
        { { "N", "ord", "" }, { "As", "dB", "60" }, { "dw", "rad", "0.2" } }
    },
    {
        EE_CAT_DSP, EE_KIND_EQ, 2, EE_FLAG_POSITIVE_SOL,
        "Kaiser Beta (As>50)", "Kaiser窗形状参数", "kaiser window beta parameter stopband",
        "b=0.1102*(As-8.7)", "0.1102*(As-8.7)", NULL, NULL, 0.0, 0.0,
        { { "b", "beta", "" }, { "As", "dB", "60" } }
    },
    {
        EE_CAT_DSP, EE_KIND_TMPL, 1, EE_FLAG_NONE,
        "Z-Transform", "Z正变换", "ztrans z transform discrete",
        "Z{x[n]}=ztrans(x,n,z)", "ztrans($0,n,z)", NULL, NULL, 0.0, 0.0,
        { { "x[n]", "seq", "a^n" } }
    },
    {
        EE_CAT_DSP, EE_KIND_TMPL, 1, EE_FLAG_NONE,
        "Inverse Z-Transform", "逆Z变换", "invztrans inverse z transform",
        "Z^-1{X(z)}=invztrans(X,z,n)", "invztrans($0,z,n)", NULL, NULL, 0.0, 0.0,
        { { "X(z)", "expr", "z/(z-0.5)" } }
    },
    {
        EE_CAT_DSP, EE_KIND_TMPL, 2, EE_FLAG_NONE,
        "Diff Eq (rsolve)", "差分方程求解", "rsolve difference equation recurrence",
        "rsolve(rec,u(n),init)", "rsolve($0,u(n),$1)", NULL, NULL, 0.0, 0.0,
        { { "rec", "eq", "u(n+1)=0.5*u(n)+1" }, { "init", "ic", "u(0)=0" } }
    },
    {
        EE_CAT_DSP, EE_KIND_TMPL, 1, EE_FLAG_NONE,
        "Radix-2 FFT", "快速傅里叶FFT", "fft dft spectrum sequence",
        "X[k]=fft([x0,x1,...])", "approx(fft($0))", NULL, NULL, 0.0, 0.0,
        { { "x", "list", "[1,0,-1,0]" } }
    },
    {
        EE_CAT_DSP, EE_KIND_TMPL, 1, EE_FLAG_NONE,
        "Radix-2 IFFT", "快速逆傅里叶IFFT", "ifft inverse fft dft sequence",
        "x[n]=ifft([X0,X1,...])", "approx(ifft($0))", NULL, NULL, 0.0, 0.0,
        { { "X", "list", "[0,2,0,2]" } }
    },
    {
        EE_CAT_DSP, EE_KIND_TMPL, 2, EE_FLAG_NONE,
        "Bilinear s -> z Sub", "双线性变换代数替换", "bilinear transform s to z iir subst",
        "H(z)=H((2/T)*(z-1)/(z+1))", "normal(subst($0,s=(2/($1))*(z-1)/(z+1)))", NULL, NULL, 0.0, 0.0,
        { { "H(s)", "tf", "1/(s+1)" }, { "T", "s", "1" } }
    },

    /* ==================== 7. Power, Digital, Phasors & Constants (EE_CAT_TOOL) ==================== */
    {
        EE_CAT_TOOL, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "Buck Duty Cycle", "Buck降压占空比", "buck dc-dc smps duty cycle",
        "D=Vo/Vi", "Vo/Vi", NULL, NULL, 0.0, 0.0,
        { { "D", "", "" }, { "Vo", "V", "3.3" }, { "Vi", "V", "12" } }
    },
    {
        EE_CAT_TOOL, EE_KIND_EQ, 5, EE_FLAG_POSITIVE_SOL | EE_FLAG_E24_HINT,
        "Buck Ripple Inductor", "Buck纹波电感L", "buck inductor ripple smps fsw",
        "L=Vo*(1-Vo/Vi)/(fsw*dI)", "Vo*(1-Vo/Vi)/(fsw*dI)", NULL, NULL, 0.0, 0.0,
        { { "L", "H", "" }, { "Vo", "V", "3.3" }, { "Vi", "V", "12" }, { "fsw", "Hz", "500k" }, { "dI", "A", "0.3" } }
    },
    {
        EE_CAT_TOOL, EE_KIND_EQ, 4, EE_FLAG_POSITIVE_SOL | EE_FLAG_E24_HINT,
        "Buck Output Ripple", "Buck输出电容纹波", "buck capacitor output voltage ripple smps",
        "dV=dI/(8*fsw*C)", "dI/(8*fsw*C)", NULL, NULL, 0.0, 0.0,
        { { "dV", "Vpp", "" }, { "dI", "A", "0.3" }, { "fsw", "Hz", "500k" }, { "C", "F", "22u" } }
    },
    {
        EE_CAT_TOOL, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "Boost Duty Cycle", "Boost升压占空比", "boost dc-dc smps duty cycle",
        "D=1-Vi/Vo", "1-Vi/Vo", NULL, NULL, 0.0, 0.0,
        { { "D", "", "" }, { "Vi", "V", "3.3" }, { "Vo", "V", "12" } }
    },
    {
        EE_CAT_TOOL, EE_KIND_EQ, 5, EE_FLAG_POSITIVE_SOL | EE_FLAG_E24_HINT,
        "Boost Ripple Inductor", "Boost纹波电感L", "boost inductor ripple smps fsw",
        "L=Vi*(1-Vi/Vo)/(fsw*dI)", "Vi*(1-Vi/Vo)/(fsw*dI)", NULL, NULL, 0.0, 0.0,
        { { "L", "H", "" }, { "Vi", "V", "3.3" }, { "Vo", "V", "12" }, { "fsw", "Hz", "500k" }, { "dI", "A", "0.5" } }
    },
    {
        EE_CAT_TOOL, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "Buck-Boost Output", "升降压输出电压", "buck boost inverting dc-dc duty",
        "Vo=Vi*D/(1-D)", "Vi*D/(1-D)", NULL, NULL, 0.0, 0.0,
        { { "Vo", "V", "" }, { "Vi", "V", "12" }, { "D", "", "0.4" } }
    },
    {
        EE_CAT_TOOL, EE_KIND_EQ, 4, EE_FLAG_POSITIVE_SOL,
        "LDO Power Loss", "LDO线性稳压功耗", "ldo linear regulator dissipation power",
        "P=(Vi-Vo)*Io", "(Vi-Vo)*Io", NULL, NULL, 0.0, 0.0,
        { { "P", "W", "" }, { "Vi", "V", "5" }, { "Vo", "V", "3.3" }, { "Io", "A", "0.5" } }
    },
    {
        EE_CAT_TOOL, EE_KIND_EQ, 5, EE_FLAG_POSITIVE_SOL,
        "MOSFET Switch Loss", "MOS管开关损耗", "mosfet switching loss smps tr tf fsw",
        "Psw=0.5*Vds*Id*tsw*fsw", "0.5*Vds*Id*tsw*fsw", NULL, NULL, 0.0, 0.0,
        { { "Psw", "W", "" }, { "Vds", "V", "12" }, { "Id", "A", "2" }, { "tsw", "tr+tf", "40n" }, { "fsw", "Hz", "200k" } }
    },
    {
        EE_CAT_TOOL, EE_KIND_EQ, 4, EE_FLAG_POSITIVE_SOL | EE_FLAG_E24_HINT,
        "555 Astable Freq", "555多谐振荡频率", "555 timer astable oscillator frequency",
        "f=1.4427/((R1+2*R2)*C)", "1.442695/((R1+2*R2)*C)", NULL, NULL, 0.0, 0.0,
        { { "f", "Hz", "" }, { "R1", "Ohm", "1k" }, { "R2", "Ohm", "10k" }, { "C", "F", "100n" } }
    },
    {
        EE_CAT_TOOL, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL,
        "555 Astable Duty", "555多谐占空比", "555 timer astable duty cycle r1 r2",
        "D=(R1+R2)/(R1+2*R2)", "(R1+R2)/(R1+2*R2)", NULL, NULL, 0.0, 0.0,
        { { "D", "", "" }, { "R1", "Ohm", "1k" }, { "R2", "Ohm", "10k" } }
    },
    {
        EE_CAT_TOOL, EE_KIND_EQ, 3, EE_FLAG_POSITIVE_SOL | EE_FLAG_E24_HINT,
        "555 Monostable tw", "555单稳态脉宽", "555 timer monostable pulse width 1.1 rc",
        "tw=1.0986*R*C", "1.098612*R*C", NULL, NULL, 0.0, 0.0,
        { { "tw", "s", "" }, { "R", "Ohm", "10k" }, { "C", "F", "10u" } }
    },
    {
        EE_CAT_TOOL, EE_KIND_EQ, 4, EE_FLAG_POSITIVE_SOL,
        "CMOS Dynamic Power", "CMOS数字动态功耗", "cmos digital dynamic power cl vdd f",
        "P=Cl*Vdd^2*f", "Cl*Vdd^2*f", NULL, NULL, 0.0, 0.0,
        { { "P", "W", "" }, { "Cl", "F", "20p" }, { "Vdd", "V", "3.3" }, { "f", "Hz", "50M" } }
    },
    {
        EE_CAT_TOOL, EE_KIND_EQ, 2, EE_FLAG_POSITIVE_SOL,
        "Rise Time <-> BW", "上升时间与信号带宽", "rise time bandwidth 0.35 digital si",
        "BW=0.35/tr", "0.35/tr", NULL, NULL, 0.0, 0.0,
        { { "BW", "Hz", "" }, { "tr", "s", "1n" } }
    },
    {
        EE_CAT_TOOL, EE_KIND_EQ, 4, EE_FLAG_POSITIVE_SOL | EE_FLAG_E24_HINT,
        "LED Series Resistor", "LED限流电阻计算", "led current limiting resistor vcc vf if",
        "R=(Vcc-Vf)/If", "(Vcc-Vf)/If", NULL, NULL, 0.0, 0.0,
        { { "R", "Ohm", "" }, { "Vcc", "V", "5" }, { "Vf", "V", "2.0" }, { "If", "A", "10m" } }
    },
    {
        EE_CAT_TOOL, EE_KIND_EQ, 5, EE_FLAG_POSITIVE_SOL | EE_FLAG_E24_HINT,
        "RC Reset Delay", "RC上电复位延迟时间", "rc power on reset delay threshold",
        "t=R*C*ln(Vcc/(Vcc-Vth))", "R*C*ln(Vcc/(Vcc-Vth))", NULL, NULL, 0.0, 0.0,
        { { "t", "s", "" }, { "R", "Ohm", "10k" }, { "C", "F", "10u" }, { "Vcc", "V", "3.3" }, { "Vth", "V", "1.65" } }
    },
    {
        EE_CAT_TOOL, EE_KIND_TMPL, 2, EE_FLAG_NONE,
        "Polar -> Rect (a+bi)", "相量极坐标转直角", "phasor polar rect complex deg",
        "r*exp(i*deg*pi/180)", "approx(($0)*exp(i*($1)*pi/180))", NULL, NULL, 0.0, 0.0,
        { { "r", "mag", "10" }, { "deg", "deg", "30" } }
    },
    {
        EE_CAT_TOOL, EE_KIND_TMPL, 1, EE_FLAG_NONE,
        "Rect -> Polar [|z|,deg]", "复数直角转极坐标", "phasor rect polar mag angle",
        "[abs(z),arg(z)*180/pi]", "approx([abs($0),arg($0)*180/pi])", NULL, NULL, 0.0, 0.0,
        { { "z", "cplx", "3+4j" } }
    },
    {
        EE_CAT_TOOL, EE_KIND_CONST, 0, EE_FLAG_NONE,
        "Boltzmann kB (J/K)", "玻尔兹曼常数kB", "const boltzmann kb thermal",
        "kB=1.380649e-23", "1.380649e-23", NULL, NULL, 0.0, 0.0, {}
    },
    {
        EE_CAT_TOOL, EE_KIND_CONST, 0, EE_FLAG_NONE,
        "Electron Charge q", "基本电荷q", "const electron charge q coulomb",
        "q=1.602176634e-19", "1.602176634e-19", NULL, NULL, 0.0, 0.0, {}
    },
    {
        EE_CAT_TOOL, EE_KIND_CONST, 0, EE_FLAG_NONE,
        "Speed of Light c0", "真空光速c0", "const speed light c0 rf",
        "c0=2.99792458e8", "2.99792458e8", NULL, NULL, 0.0, 0.0, {}
    },
    {
        EE_CAT_TOOL, EE_KIND_CONST, 0, EE_FLAG_NONE,
        "Vacuum Permittivity", "真空介电常数eps0", "const permittivity eps0 dielectric",
        "eps0=8.854187817e-12", "8.854187817e-12", NULL, NULL, 0.0, 0.0, {}
    },
    {
        EE_CAT_TOOL, EE_KIND_CONST, 0, EE_FLAG_NONE,
        "Vacuum Permeability", "真空磁导率mu0", "const permeability mu0 magnetic",
        "mu0=1.256637061e-6", "1.256637061e-6", NULL, NULL, 0.0, 0.0, {}
    },
    {
        EE_CAT_TOOL, EE_KIND_CONST, 0, EE_FLAG_NONE,
        "Planck Constant h", "普朗克常数h", "const planck h quantum photon",
        "h=6.62607015e-34", "6.62607015e-34", NULL, NULL, 0.0, 0.0, {}
    },
    {
        EE_CAT_TOOL, EE_KIND_CONST, 0, EE_FLAG_NONE,
        "Free-Space Imped eta0", "自由空间波阻抗", "const wave impedance free space 377",
        "eta0=376.730313668", "376.730313668", NULL, NULL, 0.0, 0.0, {}
    }
};
