# 电子工程 196 条教材公式与求解模板一览

FlintOS EE 应用「公式」页收录 196 条电子工程公式、符号模板与物理常数，可从桌面按 `3` 进入，或在 Calc 中按 `SHIFT + F5`、主菜单第 2 项跳转。参数输入支持 SI 工程后缀 `T/G/M/k/m/u/n/p/f` 与电工虚数 `j`，用法见 [列表统计回归与电子工程公式](../05-stats-ee.md) 与 [EE、求解器、矩阵、概率统计与工程速查](../07-standalone-apps.md)。

类型标记含义：

- `EQ`：支持正向求值与留空单参数反向求解
- `EQ+P`：支持按 `F3` 绘图绘制 2D 特征曲线
- `CAS`：带参数槽的 Giac 符号推导模板
- `C`：物理常数
- `E24`：求解电阻 `Ohm`、电容 `F` 或电感 `H` 时附注最接近的 E24 标称值与相对误差

## 电路基础与电磁场

| # | 名称 | 类型 | 公式 / 模板 | 参数 |
| --- | --- | --- | --- | --- |
| 1 | **欧姆定律**<br>Ohm's Law | EQ / E24 | $V=IR$ | `V`(V), `I`(A), `R`(Ohm) |
| 2 | **电功率**<br>Power | EQ | $P=VI$ | `P`(W), `V`(V), `I`(A) |
| 3 | **电阻功率**<br>Power $V^2/R$ | EQ / E24 | $P=\frac{V^2}{R}$ | `P`(W), `V`(V), `R`(Ohm) |
| 4 | **焦耳功耗**<br>Power $I^2R$ | EQ / E24 | $P=I^2R$ | `P`(W), `I`(A), `R`(Ohm) |
| 5 | **电阻阻抗并联**<br>Parallel $R_1\parallel R_2$ | EQ / E24 | $R_p=\frac{R_1 R_2}{R_1+R_2}$ | `Rp`(Ohm), `R1`(Ohm), `R2`(Ohm) |
| 6 | **电阻分压公式**<br>Voltage Divider | EQ / E24 | $V_o=V_i\frac{R_2}{R_1+R_2}$ | `Vo`(V), `Vi`(V), `R1`(Ohm), `R2`(Ohm) |
| 7 | **电阻分流公式**<br>Current Divider | EQ / E24 | $I_1=I_t\frac{R_2}{R_1+R_2}$ | `I1`(A), `It`(A), `R1`(Ohm), `R2`(Ohm) |
| 8 | **三角转星形等效**<br>Delta -> Y Transform | EQ / E24 | $R_1=\frac{R_b R_c}{R_a+R_b+R_c}$ | `R1`(Ohm), `Ra`(Ohm), `Rb`(Ohm), `Rc`(Ohm) |
| 9 | **星形转三角等效**<br>Y -> Delta Transform | EQ / E24 | $R_a=\frac{R_1 R_2+R_2 R_3+R_3 R_1}{R_1}$ | `Ra`(Ohm), `R1`(Ohm), `R2`(Ohm), `R3`(Ohm) |
| 10 | **最大功率传输**<br>Max Power Transfer | EQ | $P_m=\frac{V_{th}^2}{4R_s}$ | `Pm`(W), `Vth`(V), `Rs`(Ohm) |
| 11 | **电容容抗**<br>Capacitive Reactance | EQ / E24 | $X_c=\frac{1}{2\pi fC}$ | `Xc`(Ohm), `f`(Hz), `C`(F) |
| 12 | **电感感抗**<br>Inductive Reactance | EQ / E24 | $X_l=2\pi fL$ | `Xl`(Ohm), `f`(Hz), `L`(H) |
| 13 | **串联 RLC 总阻抗模**<br>RLC Impedance $\vert Z\vert$ | EQ | $Z=\sqrt{R^2+(X_l-X_c)^2}$ | `Z`(Ohm), `R`(Ohm), `Xl`(Ohm), `Xc`(Ohm) |
| 14 | **RLC 阻抗相角**<br>Impedance Phase deg | EQ | $\varphi=\arctan\!\left(\frac{X_l-X_c}{R}\right)\cdot\frac{180}{\pi}$ | `phi`(deg), `R`(Ohm), `Xl`(Ohm), `Xc`(Ohm) |
| 15 | **电容储能**<br>Capacitor Energy | EQ | $E=\frac{1}{2}CV^2$ | `E`(J), `C`(F), `V`(V) |
| 16 | **电感储能**<br>Inductor Energy | EQ | $E=\frac{1}{2}LI^2$ | `E`(J), `L`(H), `I`(A) |
| 17 | **RC 时间常数**<br>RC Time Constant | EQ / E24 | $\tau=RC$ | `tau`(s), `R`(Ohm), `C`(F) |
| 18 | **RL 时间常数**<br>RL Time Constant | EQ / E24 | $\tau=\frac{L}{R}$ | `tau`(s), `L`(H), `R`(Ohm) |
| 19 | **一阶电路三要素法**<br>1st-Order 3-Elem | EQ | $y=y_\infty+(y_0-y_\infty)e^{-t/\tau}$ | `y`, `y0`(init), `yinf`(ss), `tau`(s), `t`(s) |
| 20 | **互感耦合系数**<br>Mutual Coupling $k$ | EQ | $k=\frac{M}{\sqrt{L_1 L_2}}$ | `k`, `M`(H), `L1`(H), `L2`(H) |
| 21 | **理想变压器阻抗折合**<br>Transformer $Z$ Refl | EQ | $Z_p=Z_l n^2$ | `Zp`(Ohm), `Zl`(Ohm), `n`(N1/N2) |
| 22 | **交流有功功率**<br>AC Active Power | EQ | $P=UI\cos\!\left(\frac{\varphi\pi}{180}\right)$ | `P`(W), `U`(V), `I`(A), `phi`(deg) |
| 23 | **对称三相有功功率**<br>3-Phase Active Power | EQ | $P=\sqrt{3}\,U_l I_l\cos\!\left(\frac{\varphi\pi}{180}\right)$ | `P`(W), `Ul`(V), `Il`(A), `phi`(deg) |
| 24 | **功率因数补偿电容**<br>PF Correction Cap | EQ / E24 | $C=\frac{P(\tan\alpha_1-\tan\alpha_2)}{2\pi f U^2}$ | `C`(F), `P`(W), `U`(V), `a1`(deg), `a2`(deg) |
| 25 | **平行板电容量**<br>Parallel Plate Cap | EQ | $C=\frac{\varepsilon_0\varepsilon_r A}{d}$ | `C`(F), `er`, `A`(m2), `d`(m) |
| 26 | **长螺线管电感量**<br>Solenoid Inductance | EQ | $L=\frac{\mu_0\mu_r N^2 A}{l}$ | `L`(H), `ur`, `N`(turns), `A`(m2), `l`(m) |
| 27 | **导线电阻计算**<br>Wire Resistance | EQ | $R=\rho\frac{L}{A}$ | `R`(Ohm), `rho`(Ohm*m), `L`(m), `A`(m2) |

## 信号与系统

| # | 名称 | 类型 | 公式 / 模板 | 参数 |
| --- | --- | --- | --- | --- |
| 28 | **RC 一阶阶跃响应**<br>RC Step Response | EQ+P | $v=V_0\left(1-e^{-t/(RC)}\right)$ | `v`(V), `V0`(V), `R`(Ohm), `C`(F), `t`(s) |
| 29 | **RC 零输入指数衰减**<br>RC Natural Decay | EQ | $v=V_0 e^{-t/(RC)}$ | `v`(V), `V0`(V), `R`(Ohm), `C`(F), `t`(s) |
| 30 | **RL 一阶电流阶跃**<br>RL Current Rise | EQ+P | $i=\frac{V_0}{R}\left(1-e^{-Rt/L}\right)$ | `i`(A), `V0`(V), `R`(Ohm), `L`(H), `t`(s) |
| 31 | **RLC 固有角频率**<br>RLC Natural Freq $\omega_0$ | EQ / E24 | $\omega_0=\frac{1}{\sqrt{LC}}$ | `w0`(rad/s), `L`(H), `C`(F) |
| 32 | **串联 RLC 阻尼比**<br>Series RLC Damping | EQ / E24 | $\zeta=\frac{R}{2}\sqrt{\frac{C}{L}}$ | `z`, `R`(Ohm), `L`(H), `C`(F) |
| 33 | **并联 RLC 阻尼比**<br>Parallel RLC Damping | EQ / E24 | $\zeta=\frac{1}{2R}\sqrt{\frac{L}{C}}$ | `z`, `R`(Ohm), `L`(H), `C`(F) |
| 34 | **串联 RLC 衰减系数**<br>RLC Neper Freq $\alpha$ | EQ | $\alpha=\frac{R}{2L}$ | `a`(Np/s), `R`(Ohm), `L`(H) |
| 35 | **串联 RLC 临界阻尼电阻**<br>Critical Damp $R$ | EQ / E24 | $R_c=2\sqrt{\frac{L}{C}}$ | `Rc`(Ohm), `L`(H), `C`(F) |
| 36 | **周期信号基波角频率**<br>Fundamental Ang $\omega_0$ | EQ | $\omega_0=\frac{2\pi}{T}$ | `w0`(rad/s), `T`(s) |
| 37 | **矩形脉冲频谱**<br>Rect Pulse $\operatorname{Sa}(x)$ | EQ+P | $Y=\frac{\sin(\pi f\tau)}{\pi f\tau}$ | `Y`, `f`(Hz), `tau`(s) |
| 38 | **奈奎斯特采样定理**<br>Nyquist Sampling | EQ | $f_s=2f_{\max}$ | `fs`(Hz), `fmax`(Hz) |
| 39 | **电压增益分贝**<br>Voltage Gain dB | EQ | $G_{\mathrm{dB}}=20\log_{10}A_v$ | `Gdb`(dB), `Av`(V/V) |
| 40 | **功率增益分贝**<br>Power Gain dB | EQ | $G_{\mathrm{dB}}=10\log_{10}A_p$ | `Gdb`(dB), `Ap`(W/W) |
| 41 | **香农信道容量**<br>Shannon Capacity | EQ | $C=B\log_2(1+\mathrm{SNR})$ | `C`(bps), `B`(Hz), `SNR`(lin) |
| 42 | **拉普拉斯正变换**<br>Laplace Transform | CAS | $\mathcal{L}\{f(t)\}=\operatorname{laplace}(f,t,s)$ | `f(t)`(expr) |
| 43 | **拉普拉斯逆变换**<br>Inverse Laplace | CAS | $\mathcal{L}^{-1}\{F(s)\}=\operatorname{ilaplace}(F,s,t)$ | `F(s)`(expr) |
| 44 | **部分分式展开**<br>Partial Fractions | CAS | $\operatorname{partfrac}(F(s),s)$ | `F(s)`(expr) |
| 45 | **傅里叶三角级数系数**<br>Fourier $a_n$ & $b_n$ | CAS | $[a_n,b_n]=\operatorname{fourier}(f,t,T,n)$ | `f(t)`(expr), `T`(per) |
| 46 | **傅里叶复指数系数**<br>Fourier Complex $c_n$ | CAS | $c_n=\operatorname{fourier\_cn}(f,t,T,n)$ | `f(t)`(expr), `T`(per) |
| 47 | **傅里叶变换积分**<br>Fourier Integral | CAS | $F(\omega)=\int_{-\infty}^{\infty}f(t)e^{-i\omega t}\,dt$ | `f(t)`(expr) |
| 48 | **因果信号卷积积分**<br>Causal Convolution | CAS | $y(t)=\int_0^t f(u)g(t-u)\,du$ | `f(u)`(expr), `g(t-u)`(expr) |
| 49 | **常微分方程求解**<br>ODE Solver | CAS | $\operatorname{desolve}(\mathrm{ode},t,y)$ | `ode`(eq) |
| 50 | **信号能量积分**<br>Signal Energy | CAS | $E=\int_{-\infty}^{\infty}\vert f(t)\vert^2\,dt$ | `f(t)`(expr) |
| 51 | **群延迟求导定义**<br>Group Delay | CAS | $\tau_g=-\frac{d\varphi(\omega)}{d\omega}$ | `phi(w)`(rad) |

## 模拟电子技术

| # | 名称 | 类型 | 公式 / 模板 | 参数 |
| --- | --- | --- | --- | --- |
| 52 | **热电压**<br>Thermal Voltage $V_T$ | EQ | $V_T=\frac{k_B T}{q}$ | `Vt`(V), `T`(K) |
| 53 | **二极管肖克利方程**<br>Shockley Diode Eq | EQ | $I_D=I_S\left(e^{V_D/(nV_T)}-1\right)$ | `Id`(A), `Is`(A), `Vd`(V), `n`, `Vt`(V) |
| 54 | **二极管微变电阻**<br>Diode Dynamic $r_d$ | EQ | $r_d=\frac{nV_T}{I_D}$ | `rd`(Ohm), `n`, `Vt`(V), `Id`(A) |
| 55 | **桥式整流平均电压**<br>Bridge Rectifier $V_o$ | EQ | $V_o=0.9\,V_2$ | `Vo`(V), `V2`(Vrms) |
| 56 | **整流电容纹波电压**<br>Filter Cap Ripple | EQ / E24 | $\Delta V=\frac{I_l}{fC}$ | `dV`(Vpp), `Il`(A), `f`(Hz), `C`(F) |
| 57 | **稳压管限流电阻**<br>Zener Bias Resistor | EQ / E24 | $R=\frac{V_i-V_z}{I_z+I_l}$ | `R`(Ohm), `Vi`(V), `Vz`(V), `Iz`(A), `Il`(A) |
| 58 | **三极管跨导**<br>BJT Transcond $g_m$ | EQ | $g_m=\frac{I_C}{V_T}$ | `gm`(S), `Ic`(A), `Vt`(V) |
| 59 | **三极管输入电阻 $r_\pi$**<br>BJT Input $r_\pi$ | EQ | $r_\pi=\frac{\beta}{g_m}$ | `rpi`(Ohm), `beta`, `gm`(S) |
| 60 | **三极管输入电阻 $r_{be}$**<br>BJT $r_{be}$ | EQ | $r_{be}=r_{bb'}+(1+\beta)\frac{V_T}{I_E}$ | `rbe`(Ohm), `rbb`(Ohm), `beta`, `Vt`(V), `Ie`(A) |
| 61 | **三极管输出电阻**<br>BJT Early $r_o$ | EQ | $r_o=\frac{V_A}{I_C}$ | `ro`(Ohm), `Va`(V), `Ic`(A) |
| 62 | **共射放大电压增益**<br>CE Stage Gain $A_v$ | EQ | $A_v=-g_m\frac{R_c R_l}{R_c+R_l}$ | `Av`(V/V), `gm`(S), `Rc`(Ohm), `Rl`(Ohm) |
| 63 | **射极跟随器输入电阻**<br>Emitter Follower $R_i$ | EQ | $R_i=r_\pi+(1+\beta)R_e$ | `Ri`(Ohm), `rpi`(Ohm), `beta`, `Re`(Ohm) |
| 64 | **密勒效应等效电容**<br>Miller Capacitance | EQ | $C_m=C_\mu(1+\vert A_v\vert)$ | `Cm`(F), `Cu`(F), `Av`($\vert A_v\vert$) |
| 65 | **晶体管特征频率**<br>BJT Transition $f_T$ | EQ | $f_T=\frac{g_m}{2\pi(C_\pi+C_\mu)}$ | `fT`(Hz), `gm`(S), `Cpi`(F), `Cu`(F) |
| 66 | **MOS 管饱和区电流**<br>MOSFET Sat Current | EQ | $I_D=\frac{1}{2}k_n(V_{GS}-V_{th})^2$ | `Id`(A), `kn`(A/V2), `Vgs`(V), `Vth`(V) |
| 67 | **MOS 管跨导 电流法**<br>MOSFET $g_m$ from $I_D,k_n$ | EQ | $g_m=\sqrt{2k_n I_D}$ | `gm`(S), `kn`(A/V2), `Id`(A) |
| 68 | **MOS 管跨导 过驱动法**<br>MOSFET $g_m$ from $I_D,V_{ov}$ | EQ | $g_m=\frac{2I_D}{V_{ov}}$ | `gm`(S), `Id`(A), `Vov`(V) |
| 69 | **反相运放电压增益**<br>Inverting OpAmp | EQ / E24 | $A_v=-\frac{R_f}{R_{\mathrm{in}}}$ | `Av`(V/V), `Rf`(Ohm), `Rin`(Ohm) |
| 70 | **同相运放电压增益**<br>Non-Inverting OpAmp | EQ / E24 | $A_v=1+\frac{R_f}{R_g}$ | `Av`(V/V), `Rf`(Ohm), `Rg`(Ohm) |
| 71 | **仪表放大器增益**<br>Instrumentation Amp | EQ / E24 | $A_v=\left(1+\frac{2R_1}{R_g}\right)\frac{R_3}{R_2}$ | `Av`(V/V), `R1`(Ohm), `Rg`(Ohm), `R2`(Ohm), `R3`(Ohm) |
| 72 | **负反馈闭环增益**<br>Neg Feedback Gain $A_f$ | EQ | $A_f=\frac{A}{1+AF}$ | `Af`, `A`(open), `F`(beta) |
| 73 | **运放增益带宽积**<br>OpAmp GBW Bandwidth | EQ | $f_3=\frac{\mathrm{GBW}}{A_v}$ | `f3`(Hz), `GBW`(Hz), `Av`(V/V) |
| 74 | **压摆率满功率带宽**<br>Slew Rate Full-Pwr | EQ | $f_p=\frac{\mathrm{SR}}{2\pi V_p}$ | `fp`(Hz), `SR`(V/s), `Vp`(V) |
| 75 | **共模抑制比**<br>CMRR dB | EQ | $\mathrm{CMRR}=20\log_{10}\!\left(\frac{A_d}{A_c}\right)$ | `CMRR`(dB), `Ad`(diff), `Ac`(cm) |
| 76 | **一阶 RC 低通滤波**<br>RC 1st Low-Pass | EQ+P / E24 | $f_c=\frac{1}{2\pi RC}$ | `fc`(Hz), `R`(Ohm), `C`(F) |
| 77 | **一阶 RC 高通滤波**<br>RC 1st High-Pass | EQ+P / E24 | $f_c=\frac{1}{2\pi RC}$ | `fc`(Hz), `R`(Ohm), `C`(F) |
| 78 | **Sallen-Key 二阶低通**<br>Sallen-Key 2nd LPF | EQ+P / E24 | $f_0=\frac{1}{2\pi\sqrt{R_1 R_2 C_1 C_2}}$ | `f0`(Hz), `R1`(Ohm), `R2`(Ohm), `C1`(F), `C2`(F) |
| 79 | **Sallen-Key 品质因数**<br>Sallen-Key $Q$ Factor | EQ | $Q=\frac{\sqrt{R_1 R_2 C_1 C_2}}{C_2(R_1+R_2)}$ | `Q`, `R1`(Ohm), `R2`(Ohm), `C1`(F), `C2`(F) |
| 80 | **文氏电桥振荡频率**<br>Wien Bridge Osc | EQ / E24 | $f_0=\frac{1}{2\pi RC}$ | `f0`(Hz), `R`(Ohm), `C`(F) |
| 81 | **乙类功放最大输出功率**<br>Class-B OCL Max $P$ | EQ | $P_{om}=\frac{V_{cc}^2}{2R_l}$ | `Pom`(W), `Vcc`(V), `Rl`(Ohm) |
| 82 | **电阻热噪声电压**<br>Thermal Noise $V_{\mathrm{rms}}$ | EQ | $V_n=\sqrt{4k_B TRB}$ | `Vn`(V), `T`(K), `R`(Ohm), `B`(Hz) |
| 83 | **散粒噪声电流**<br>Shot Noise $I_{\mathrm{rms}}$ | EQ | $I_n=\sqrt{2qI_DB}$ | `In`(A), `Id`(A), `B`(Hz) |
| 84 | **器件结温与热阻**<br>Junction Temp $T_j$ | EQ | $T_j=T_a+PR_{ja}$ | `Tj`(C), `Ta`(C), `P`(W), `Rja`(C/W) |

## 高频电子线路与微波

| # | 名称 | 类型 | 公式 / 模板 | 参数 |
| --- | --- | --- | --- | --- |
| 85 | **LC 谐振频率**<br>LC Resonance Freq | EQ / E24 | $f_0=\frac{1}{2\pi\sqrt{LC}}$ | `f0`(Hz), `L`(H), `C`(F) |
| 86 | **谐振回路特性阻抗**<br>Tank Char Imped $\rho$ | EQ | $\rho=\sqrt{\frac{L}{C}}$ | `rho`(Ohm), `L`(H), `C`(F) |
| 87 | **并联谐振等效阻抗**<br>Parallel Tank $R_p$ | EQ | $R_p=Q^2 r$ | `Rp`(Ohm), `Q`, `r`(Ohm) |
| 88 | **谐振 Q 值与 3dB 带宽**<br>Tank $Q$ & Bandwidth | EQ+P | $\mathrm{BW}=\frac{f_0}{Q}$ | `BW`(Hz), `f0`(Hz), `Q` |
| 89 | **抽头接入系数折合**<br>Tap Imped Transform | EQ | $R_p=\frac{R}{p^2}$ | `Rp`(Ohm), `R`(Ohm), `p`(ratio) |
| 90 | **考毕兹串联等效电容**<br>Colpitts Equiv Cap | EQ / E24 | $C_s=\frac{C_1 C_2}{C_1+C_2}$ | `Cs`(F), `C1`(F), `C2`(F) |
| 91 | **L 型阻抗匹配 Q 值**<br>L-Match Network $Q$ | EQ | $Q=\sqrt{\frac{R_h}{R_l}-1}$ | `Q`, `Rh`(Ohm), `Rl`(Ohm) |
| 92 | **L 型匹配串联电抗**<br>L-Match Series $X_s$ | EQ | $X_s=QR_l$ | `Xs`(Ohm), `Q`, `Rl`(Ohm) |
| 93 | **L 型匹配并联电抗**<br>L-Match Shunt $X_p$ | EQ | $X_p=\frac{R_h}{Q}$ | `Xp`(Ohm), `Rh`(Ohm), `Q` |
| 94 | **四分之一波长变换**<br>Quarter-Wave $Z_0$ | EQ | $Z_0=\sqrt{Z_s Z_l}$ | `Z0`(Ohm), `Zs`(Ohm), `Zl`(Ohm) |
| 95 | **介质波导波长**<br>Guided Wavelength | EQ | $\lambda=\frac{c_0}{f\sqrt{\varepsilon_r}}$ | `lam`(m), `f`(Hz), `er` |
| 96 | **电磁波相速**<br>Phase Velocity $v_p$ | EQ | $v_p=\frac{c_0}{\sqrt{\varepsilon_r}}$ | `vp`(m/s), `er` |
| 97 | **传输线电长度**<br>Electrical Length | EQ | $\theta=\frac{360\,l}{\lambda}$ | `th`(deg), `l`(m), `lam`(m) |
| 98 | **无耗线特性阻抗**<br>Lossless T-Line $Z_0$ | EQ | $Z_0=\sqrt{\frac{L_0}{C_0}}$ | `Z0`(Ohm), `L0`(H/m), `C0`(F/m) |
| 99 | **反射系数**<br>Reflection Coeff $\Gamma$ | EQ | $\Gamma=\frac{Z_l-Z_0}{Z_l+Z_0}$ | `G`, `Zl`(Ohm), `Z0`(Ohm) |
| 100 | **驻波比 VSWR**<br>VSWR from $\vert\Gamma\vert$ | EQ | $\mathrm{SWR}=\frac{1+g}{1-g}$ | `SWR`, `g`($\vert\Gamma\vert$) |
| 101 | **回波损耗**<br>Return Loss dB | EQ | $\mathrm{RL}=-20\log_{10}g$ | `RL`(dB), `g`($\vert\Gamma\vert$) |
| 102 | **失配损耗**<br>Mismatch Loss dB | EQ | $\mathrm{ML}=-10\log_{10}(1-g^2)$ | `ML`(dB), `g`($\vert\Gamma\vert$) |
| 103 | **无耗线输入阻抗**<br>T-Line Input $Z_{\mathrm{in}}$ | EQ | $Z_{\mathrm{in}}=Z_0\frac{Z_l+iZ_0\tan(2\pi l)}{Z_0+iZ_l\tan(2\pi l)}$ | `Zin`(Ohm), `Zl`(Ohm), `Z0`(Ohm), `l`(lam) |
| 104 | **同轴线特性阻抗**<br>Coax Line $Z_0$ | EQ | $Z_0=\frac{60}{\sqrt{\varepsilon_r}}\ln\!\left(\frac{D}{d}\right)$ | `Z0`(Ohm), `er`, `D`(mm), `d`(mm) |
| 105 | **微带线有效介电常数**<br>Microstrip Eff $\varepsilon_r$ | EQ | $\varepsilon_e=\frac{\varepsilon_r+1}{2}+\frac{\varepsilon_r-1}{2\sqrt{1+12h/w}}$ | `ee`, `er`, `w`(mm), `h`(mm) |
| 106 | **AM 调幅发射效率**<br>AM Modulation Eff | EQ | $\eta=\frac{m^2}{2+m^2}$ | `eta`, `m`(idx) |
| 107 | **FM 卡森带宽公式**<br>FM Carson Bandwidth | EQ | $\mathrm{BW}=2(\Delta f+f_m)$ | `BW`(Hz), `df`(Hz), `fm`(Hz) |
| 108 | **FM 调频指数**<br>FM Modulation Index | EQ | $m_f=\frac{\Delta f}{f_m}$ | `mf`, `df`(Hz), `fm`(Hz) |
| 109 | **超外差镜像频率**<br>Superhet Image Freq | EQ | $f_{\mathrm{im}}=f_{\mathrm{rf}}+2f_{\mathrm{if}}$ | `fim`(Hz), `frf`(Hz), `fif`(Hz) |
| 110 | **三阶交调截点**<br>Third-Order IIP3 | EQ | $\mathrm{IIP3}=P_{\mathrm{in}}+\frac{\Delta P}{2}$ | `IIP3`(dBm), `Pin`(dBm), `dP`(dBc) |
| 111 | **自由空间路损**<br>Free-Space Path Loss | EQ | $L=20\log_{10}d+20\log_{10}f-147.55$ | `L`(dB), `d`(m), `f`(Hz) |
| 112 | **弗里斯链路接收功率**<br>Friis Link Budget | EQ | $P_r=P_t+G_t+G_r-L_{\mathrm{fs}}$ | `Pr`(dBm), `Pt`(dBm), `Gt`(dBi), `Gr`(dBi), `Lfs`(dB) |
| 113 | **天线有效接收口径**<br>Antenna Eff Area $A_e$ | EQ | $A_e=\frac{G\lambda^2}{4\pi}$ | `Ae`(m2), `G`(lin), `lam`(m) |
| 114 | **级联噪声系数**<br>Friis Noise Factor | EQ | $F=F_1+\frac{F_2-1}{G_1}$ | `F`(lin), `F1`(lin), `F2`(lin), `G1`(lin) |
| 115 | **等效噪声温度**<br>Noise Temp $T_e$ | EQ | $T_e=290\left(10^{\mathrm{NF}/10}-1\right)$ | `Te`(K), `NF`(dB) |
| 116 | **接收机灵敏度**<br>Rx Sensitivity dBm | EQ | $S=-174+10\log_{10}B+\mathrm{NF}+\mathrm{SNR}$ | `S`(dBm), `B`(Hz), `NF`(dB), `SNR`(dB) |
| 117 | **dBm 与功率瓦互转**<br>dBm <-> Power W | EQ | $P_{\mathrm{dBm}}=10\log_{10}(1000P)$ | `Pdbm`(dBm), `P`(W) |
| 118 | **dBm 转 50Ω 有效电压**<br>dBm to 50 ohm $V_{\mathrm{rms}}$ | EQ | $V=\sqrt{50\cdot 10^{(P-30)/10}}$ | `V`(Vrms), `P`(dBm) |
| 119 | **铜导体趋肤深度**<br>Copper Skin Depth | EQ | $d=\frac{1}{\sqrt{\pi f\mu_0\sigma}}$ | `d`(m), `f`(Hz) |

## 自动控制原理

| # | 名称 | 类型 | 公式 / 模板 | 参数 |
| --- | --- | --- | --- | --- |
| 120 | **一阶系统调节时间 2%**<br>1st-Order $t_s$ 2% | EQ | $t_s=4T$ | `ts`(s), `T`(s) |
| 121 | **一阶系统调节时间 5%**<br>1st-Order $t_s$ 5% | EQ | $t_s=3T$ | `ts`(s), `T`(s) |
| 122 | **二阶阻尼振荡频率**<br>2nd-Order Damped $\omega_d$ | EQ+P | $\omega_d=\omega_n\sqrt{1-\zeta^2}$ | `wd`(rad/s), `wn`(rad/s), `z`(zeta) |
| 123 | **二阶超调量**<br>Overshoot $M_p$ % | EQ | $M_p=100\,e^{-\pi\zeta/\sqrt{1-\zeta^2}}$ | `Mp`(%), `z`(zeta) |
| 124 | **二阶上升时间**<br>Rise Time $t_r$ | EQ | $t_r=\frac{\pi-\arccos\zeta}{\omega_n\sqrt{1-\zeta^2}}$ | `tr`(s), `wn`(rad/s), `z`(zeta) |
| 125 | **二阶峰值时间**<br>Peak Time $t_p$ | EQ | $t_p=\frac{\pi}{\omega_n\sqrt{1-\zeta^2}}$ | `tp`(s), `wn`(rad/s), `z`(zeta) |
| 126 | **二阶调节时间 2%**<br>Settling Time 2% | EQ | $t_s=\frac{4}{\zeta\omega_n}$ | `ts`(s), `z`(zeta), `wn`(rad/s) |
| 127 | **二阶调节时间 5%**<br>Settling Time 5% | EQ | $t_s=\frac{3}{\zeta\omega_n}$ | `ts`(s), `z`(zeta), `wn`(rad/s) |
| 128 | **阶跃稳态误差**<br>Step SS Error $K_p$ | EQ | $e_{ss}=\frac{1}{1+K_p}$ | `ess`, `Kp` |
| 129 | **斜坡稳态误差**<br>Ramp SS Error $K_v$ | EQ | $e_{ss}=\frac{1}{K_v}$ | `ess`, `Kv`(1/s) |
| 130 | **抛物线稳态误差**<br>Accel SS Error $K_a$ | EQ | $e_{ss}=\frac{1}{K_a}$ | `ess`, `Ka`(1/s2) |
| 131 | **根轨迹渐近线交点**<br>Root Locus Centroid | EQ | $\sigma_a=\frac{\sum p-\sum z}{n-m}$ | `sa`, `sp`(sum p), `sz`(sum z), `d`(n-m) |
| 132 | **根轨迹渐近线倾角**<br>Root Locus Angle | EQ | $\varphi=\frac{(2k+1)\cdot 180^\circ}{n-m}$ | `phi`(deg), `k`(0,1..), `d`(n-m) |
| 133 | **三阶劳斯稳定临界值**<br>3rd Routh Crit $K$ | EQ | $a_3=\frac{a_1 a_2}{a_0}$ | `a3`(max), `a0`(s3), `a1`(s2), `a2`(s1) |
| 134 | **二阶谐振频率**<br>Resonant Freq $\omega_r$ | EQ | $\omega_r=\omega_n\sqrt{1-2\zeta^2}$ | `wr`(rad/s), `wn`(rad/s), `z`(zeta) |
| 135 | **二阶谐振峰值**<br>Resonant Peak $M_r$ | EQ | $M_r=\frac{1}{2\zeta\sqrt{1-\zeta^2}}$ | `Mr`, `z`(zeta) |
| 136 | **二阶闭环截止带宽**<br>Closed-Loop BW $\omega_b$ | EQ | $\omega_b=\omega_n\sqrt{1-2\zeta^2+\sqrt{4\zeta^4-4\zeta^2+2}}$ | `wb`(rad/s), `wn`(rad/s), `z`(zeta) |
| 137 | **二阶精确相角裕度**<br>2nd Phase Margin | EQ | $\mathrm{PM}=\arctan\!\left(\frac{2\zeta}{\sqrt{\sqrt{1+4\zeta^4}-2\zeta^2}}\right)\cdot\frac{180}{\pi}$ | `PM`(deg), `z`(zeta) |
| 138 | **超前校正最大相角**<br>Lead Comp Max Phase | EQ | $\varphi_m=\arcsin\!\left(\frac{\alpha-1}{\alpha+1}\right)\cdot\frac{180}{\pi}$ | `pm`(deg), `a`(alpha) |
| 139 | **超前校正中心频率**<br>Lead Comp Freq $\omega_m$ | EQ | $\omega_m=\frac{1}{T\sqrt{\alpha}}$ | `wm`(rad/s), `T`(s), `a`(alpha) |
| 140 | **超前校正中心增益**<br>Lead Gain at $\omega_m$ | EQ | $L=10\log_{10}\alpha$ | `L`(dB), `a`(alpha) |
| 141 | **闭环传递函数化简**<br>Closed-Loop $G/(1+GH)$ | CAS | $T(s)=\frac{G}{1+GH}$ | `G(s)`(tf), `H(s)`(fb) |
| 142 | **系统零极点求解**<br>Poles / Zeros | CAS | $\operatorname{czeros}(P(s),s)$ | `P(s)`(poly) |
| 143 | **PID 控制器传递函数**<br>PID Transfer Func | CAS | $C(s)=K_p\left(1+\frac{1}{T_i s}+T_d s\right)$ | `Kp`, `Ti`(s), `Td`(s) |
| 144 | **终值定理稳态值**<br>Final Value Theorem | CAS | $y(\infty)=\lim_{s\to 0}sY(s)$ | `Y(s)`(expr) |
| 145 | **初值定理初始值**<br>Initial Value Theorem | CAS | $y(0^+)=\lim_{s\to\infty}sY(s)$ | `Y(s)`(expr) |
| 146 | **状态空间转传函**<br>State-Space $G(s)$ | CAS | $G(s)=C(sI-A)^{-1}B$ | `A`(mat), `B`(vec), `C`(row) |

## 数字信号处理

| # | 名称 | 类型 | 公式 / 模板 | 参数 |
| --- | --- | --- | --- | --- |
| 147 | **采样周期**<br>Sampling Period $T_s$ | EQ | $T_s=\frac{1}{f_s}$ | `Ts`(s), `fs`(Hz) |
| 148 | **FFT 频率分辨率**<br>FFT Freq Resolution | EQ | $\Delta f=\frac{f_s}{N}$ | `df`(Hz), `fs`(Hz), `N`(pts) |
| 149 | **FFT 观测时间窗长**<br>FFT Record Length | EQ | $T_w=\frac{N}{f_s}$ | `Tw`(s), `N`(pts), `fs`(Hz) |
| 150 | **数字角频率**<br>Digital Ang Freq $\omega$ | EQ | $\omega=\frac{2\pi f}{f_s}$ | `w`(rad), `f`(Hz), `fs`(Hz) |
| 151 | **DFT 第 $k$ 谱线频率**<br>DFT Bin $k$ -> Freq | EQ | $f=\frac{kf_s}{N}$ | `f`(Hz), `k`(bin), `fs`(Hz), `N`(pts) |
| 152 | **基 2-FFT 复数乘法次数**<br>Radix-2 FFT Mults | EQ | $M=\frac{N}{2}\log_2 N$ | `M`(ops), `N`(pts) |
| 153 | **线性卷积无混叠长度**<br>Linear Conv Length | EQ | $L=N_1+N_2-1$ | `L`(pts), `N1`(len), `N2`(len) |
| 154 | **ADC 量化信噪比**<br>ADC SQNR & ENOB | EQ | $\mathrm{SNR}=6.02N+1.76$ | `SNR`(dB), `N`(bits) |
| 155 | **过采样信噪比增益**<br>Oversampling Gain | EQ | $\Delta\mathrm{SNR}=10\log_{10}(\mathrm{OSR})$ | `dSNR`(dB), `OSR`(ratio) |
| 156 | **ADC 量化步长 LSB**<br>ADC LSB Step Size | EQ | $Q=\frac{V_{\mathrm{ref}}}{2^N}$ | `Q`(V), `Vref`(V), `N`(bits) |
| 157 | **均匀量化噪声均方根**<br>Quant Noise RMS | EQ | $e_{\mathrm{rms}}=\frac{Q}{\sqrt{12}}$ | `erms`(V), `Q`(V) |
| 158 | **时钟抖动极限信噪比**<br>Clock Jitter SNR | EQ | $\mathrm{SNR}=-20\log_{10}(2\pi f_{\mathrm{in}}t_j)$ | `SNR`(dB), `fin`(Hz), `tj`(s) |
| 159 | **双线性频率预畸变**<br>Bilinear Prewarp | EQ | $\Omega=\frac{2}{T}\tan\!\left(\frac{\omega}{2}\right)$ | `W`(rad/s), `T`(s), `w`(rad) |
| 160 | **巴特沃斯低通阶数**<br>Butterworth Order $N$ | EQ | $N=\frac{\log_{10}\!\left(\frac{10^{0.1A_s}-1}{10^{0.1A_p}-1}\right)}{2\log_{10}(\omega_s/\omega_p)}$ | `N`(ord), `Ap`(dB), `As`(dB), `wp`(Hz), `ws`(Hz) |
| 161 | **巴特沃斯幅频响应**<br>Butterworth $\vert H\vert$ dB | EQ+P | $G_{\mathrm{dB}}=-10\log_{10}\!\left(1+\left(\frac{f}{f_c}\right)^{2N}\right)$ | `GdB`(dB), `f`(Hz), `fc`(Hz), `N`(ord) |
| 162 | **FIR 线性相位群延迟**<br>FIR Group Delay | EQ | $t_g=\frac{N-1}{2f_s}$ | `gd`(s), `N`(taps), `fs`(Hz) |
| 163 | **汉明窗 FIR 阶数估算**<br>Hamming Window $N$ | EQ | $N=\frac{6.6\pi}{\Delta\omega}$ | `N`(taps), `dw`(rad) |
| 164 | **布莱克曼窗 FIR 阶数**<br>Blackman Window $N$ | EQ | $N=\frac{11\pi}{\Delta\omega}$ | `N`(taps), `dw`(rad) |
| 165 | **Kaiser 窗阶数估算**<br>Kaiser Filter Order | EQ | $N=\frac{A_s-7.95}{2.285\,\Delta\omega}$ | `N`(ord), `As`(dB), `dw`(rad) |
| 166 | **Kaiser 窗形状参数**<br>Kaiser $\beta$ | EQ | $\beta=0.1102(A_s-8.7)$ | `b`(beta), `As`(dB) |
| 167 | **Z 正变换**<br>Z-Transform | CAS | $\mathcal{Z}\{x[n]\}=\operatorname{ztrans}(x,n,z)$ | `x[n]`(seq) |
| 168 | **逆 Z 变换**<br>Inverse Z-Transform | CAS | $\mathcal{Z}^{-1}\{X(z)\}=\operatorname{invztrans}(X,z,n)$ | `X(z)`(expr) |
| 169 | **差分方程求解**<br>Diff Eq | CAS | $\operatorname{rsolve}(\mathrm{rec},u(n),\mathrm{init})$ | `rec`(eq), `init`(ic) |
| 170 | **快速傅里叶 FFT**<br>Radix-2 FFT | CAS | $X[k]=\operatorname{fft}([x_0,x_1,\dots])$ | `x`(list) |
| 171 | **快速逆傅里叶 IFFT**<br>Radix-2 IFFT | CAS | $x[n]=\operatorname{ifft}([X_0,X_1,\dots])$ | `X`(list) |
| 172 | **双线性变换代数替换**<br>Bilinear $s\to z$ Sub | CAS | $H(z)=H\!\left(\frac{2}{T}\frac{z-1}{z+1}\right)$ | `H(s)`(tf), `T`(s) |

## 开关电源、数字电路、相量与物理常数

| # | 名称 | 类型 | 公式 / 模板 | 参数 |
| --- | --- | --- | --- | --- |
| 173 | **Buck 降压占空比**<br>Buck Duty Cycle | EQ | $D=\frac{V_o}{V_i}$ | `D`, `Vo`(V), `Vi`(V) |
| 174 | **Buck 纹波电感**<br>Buck Ripple Inductor | EQ / E24 | $L=\frac{V_o(1-V_o/V_i)}{f_{\mathrm{sw}}\Delta I}$ | `L`(H), `Vo`(V), `Vi`(V), `fsw`(Hz), `dI`(A) |
| 175 | **Buck 输出电容纹波**<br>Buck Output Ripple | EQ / E24 | $\Delta V=\frac{\Delta I}{8f_{\mathrm{sw}}C}$ | `dV`(Vpp), `dI`(A), `fsw`(Hz), `C`(F) |
| 176 | **Boost 升压占空比**<br>Boost Duty Cycle | EQ | $D=1-\frac{V_i}{V_o}$ | `D`, `Vi`(V), `Vo`(V) |
| 177 | **Boost 纹波电感**<br>Boost Ripple Inductor | EQ / E24 | $L=\frac{V_i(1-V_i/V_o)}{f_{\mathrm{sw}}\Delta I}$ | `L`(H), `Vi`(V), `Vo`(V), `fsw`(Hz), `dI`(A) |
| 178 | **升降压输出电压**<br>Buck-Boost Output | EQ | $V_o=V_i\frac{D}{1-D}$ | `Vo`(V), `Vi`(V), `D` |
| 179 | **LDO 线性稳压功耗**<br>LDO Power Loss | EQ | $P=(V_i-V_o)I_o$ | `P`(W), `Vi`(V), `Vo`(V), `Io`(A) |
| 180 | **MOS 管开关损耗**<br>MOSFET Switch Loss | EQ | $P_{\mathrm{sw}}=\frac{1}{2}V_{ds}I_d t_{\mathrm{sw}} f_{\mathrm{sw}}$ | `Psw`(W), `Vds`(V), `Id`(A), `tsw`(tr+tf), `fsw`(Hz) |
| 181 | **555 多谐振荡频率**<br>555 Astable Freq | EQ / E24 | $f=\frac{1.4427}{(R_1+2R_2)C}$ | `f`(Hz), `R1`(Ohm), `R2`(Ohm), `C`(F) |
| 182 | **555 多谐占空比**<br>555 Astable Duty | EQ | $D=\frac{R_1+R_2}{R_1+2R_2}$ | `D`, `R1`(Ohm), `R2`(Ohm) |
| 183 | **555 单稳态脉宽**<br>555 Monostable $t_w$ | EQ / E24 | $t_w=1.0986\,RC$ | `tw`(s), `R`(Ohm), `C`(F) |
| 184 | **CMOS 数字动态功耗**<br>CMOS Dynamic Power | EQ | $P=C_l V_{dd}^2 f$ | `P`(W), `Cl`(F), `Vdd`(V), `f`(Hz) |
| 185 | **上升时间与信号带宽**<br>Rise Time <-> BW | EQ | $\mathrm{BW}=\frac{0.35}{t_r}$ | `BW`(Hz), `tr`(s) |
| 186 | **LED 限流电阻计算**<br>LED Series Resistor | EQ / E24 | $R=\frac{V_{cc}-V_f}{I_f}$ | `R`(Ohm), `Vcc`(V), `Vf`(V), `If`(A) |
| 187 | **RC 上电复位延迟**<br>RC Reset Delay | EQ / E24 | $t=RC\ln\!\left(\frac{V_{cc}}{V_{cc}-V_{th}}\right)$ | `t`(s), `R`(Ohm), `C`(F), `Vcc`(V), `Vth`(V) |
| 188 | **相量极坐标转直角**<br>Polar -> Rect | CAS | $re^{i\theta\pi/180}$ | `r`(mag), `deg`(deg) |
| 189 | **复数直角转极坐标**<br>Rect -> Polar | CAS | $[\vert z\vert,\arg(z)\cdot\frac{180}{\pi}]$ | `z`(cplx) |
| 190 | **玻尔兹曼常数**<br>Boltzmann $k_B$ | C | $k_B=1.380649\times 10^{-23}\,\mathrm{J/K}$ | — |
| 191 | **基本电荷**<br>Electron Charge $q$ | C | $q=1.602176634\times 10^{-19}\,\mathrm{C}$ | — |
| 192 | **真空光速**<br>Speed of Light $c_0$ | C | $c_0=2.99792458\times 10^8\,\mathrm{m/s}$ | — |
| 193 | **真空介电常数**<br>Vacuum Permittivity $\varepsilon_0$ | C | $\varepsilon_0=8.854187817\times 10^{-12}\,\mathrm{F/m}$ | — |
| 194 | **真空磁导率**<br>Vacuum Permeability $\mu_0$ | C | $\mu_0=1.256637061\times 10^{-6}\,\mathrm{H/m}$ | — |
| 195 | **普朗克常数**<br>Planck Constant $h$ | C | $h=6.62607015\times 10^{-34}\,\mathrm{J\cdot s}$ | — |
| 196 | **自由空间波阻抗**<br>Free-Space Imped $\eta_0$ | C | $\eta_0=376.730313668\,\Omega$ | — |
