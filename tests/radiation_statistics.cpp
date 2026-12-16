#include "Simulation.hpp"
#include <array>
#include <cmath>
#include <iostream>

using namespace sim;
namespace {
// Independent numerical integration of Planck's photon-number density in
// x = hc/(lambda kT), normalized by 2*zeta(3).
double photonFraction(double a,double b) {
    constexpr int n=2000;
    const double h=(b-a)/n;
    auto density=[](double x) { return x==0 ? 0. : x*x/std::expm1(x); };
    double sum=density(a)+density(b);
    for(int i=1;i<n;++i) sum+=(i%2?4:2)*density(a+i*h);
    return sum*h/(3*2.4041138063191885);
}
}
int main() {
    constexpr int trials=30000;
    constexpr std::array<double,6> boundaries{0,1,2,3,5,40};
    struct Case { float celsius; int sigma, packet; };
    constexpr Case cases[]={{500,2000000,1240},{500,2000000,1},
                            {1500,100000,500},{1500,100000,50},
                            {4000,100000,4440},{4000,100000,1000}};
    for(const auto test:cases) {
        Simulation s(256,256); s.clearSpace(); s.setSeed(43122);
        s.setRadiationStrength(test.sigma); s.setPacketEnergyMilli(test.packet);
        if(!s.spawn(Material::Carbon,120,120)) return 1;
        double energy=0; int emitted=0; std::array<int,5> bins{};
        const double temp=double(test.celsius)-MinTemperature;
        const double expected=test.sigma*1e-19*std::pow(temp,4);
        for(int i=0;i<trials;++i) {
            s.setTemperature(120,120,test.celsius);
            s.advanceRadiation();
            if(s.photons().empty()) continue;
            if(s.photons().size()!=1) return 2;
            const auto& p=s.photons()[0];
            energy+=p.energy(); ++emitted;
            const double x=1.438776877e7/(p.wavelength*temp);
            for(int j=0;j<5;++j) if(x>=boundaries[j] && x<boundaries[j+1]) { ++bins[j]; break; }
            const int px=int(std::floor(p.x)),py=int(std::floor(p.y));
            if(!s.erasePhotonAt(px,py)) return 3;
        }
        const double observed=energy/trials;
        const double relative=observed/expected;
        std::cout << "T=" << test.celsius << " sigma=" << test.sigma << " packet=" << test.packet
                  << " emissions=" << emitted << " rate=" << relative << '\n';
        if(emitted<4000 || std::abs(relative-1)>.06) return 4;
        for(int j=0;j<5;++j) {
            const double actual=double(bins[j])/emitted;
            const double theoretical=photonFraction(boundaries[j],boundaries[j+1]);
            if(std::abs(actual-theoretical)>.025) {
                std::cerr << "bin " << j << " actual=" << actual << " expected=" << theoretical << '\n';
                return 5;
            }
        }
    }
    // In the unsaturated regime, bundle size divided by sqrt(T) is
    // temperature-independent, and emission probability scales as T^2.5.
    double referenceWeightRatio=0, referenceRate=0;
    for(float celsius : {1500.f,4000.f}) {
        Simulation s(256,256); s.clearSpace(); s.setSeed(983);
        s.setRadiationStrength(2000000); s.setPacketEnergyMilli(50000);
        s.spawn(Material::Carbon,120,120);
        const double kelvin=double(celsius)-MinTemperature;
        int count=0; double weights=0;
        for(int i=0;i<100000;++i) {
            s.setTemperature(120,120,celsius); s.advanceRadiation();
            if(s.photons().empty()) continue;
            const auto& photon=s.photons()[0]; weights+=photon.weight; ++count;
            s.erasePhotonAt(int(std::floor(photon.x)),int(std::floor(photon.y)));
        }
        if(count<1000) return 9;
        const double weightRatio=weights/count/std::sqrt(kelvin);
        const double rate=count/100000.0;
        if(referenceWeightRatio) {
            if(std::abs(weightRatio/referenceWeightRatio-1)>.005) return 10;
            const double expectedRatio=std::pow(kelvin/(1500.-MinTemperature),2.5);
            if(std::abs(rate/referenceRate/expectedRatio-1)>.06) return 11;
        } else { referenceWeightRatio=weightRatio; referenceRate=rate; }
        std::cout << "sqrt(T) T=" << celsius << " pixels=" << count << " normalized bundle=" << weightRatio << '\n';
    }
    // The physical energy floor intentionally limits emission when a packet
    // would cool a particle below absolute zero. This is a known exception to
    // the unbounded sigma*T^4 expectation, not energy creation.
    Simulation limited(256,256); limited.clearSpace(); limited.setSeed(441);
    limited.setRadiationStrength(2000000); limited.setPacketEnergyMilli(1000);
    limited.spawn(Material::Anar,120,120);
    double energy=0;
    for(int i=0;i<trials;++i) {
        limited.setTemperature(120,120,MaxTemperature);
        limited.advanceRadiation();
        if(limited.photons().size()!=1) return 6;
        const auto& p=limited.photons()[0];
        energy+=p.energy();
        const auto* matter=limited.particles().get(limited.planetoid().grid.at(120,120));
        if(matter->temperature<MinTemperature) return 7;
        limited.erasePhotonAt(int(std::floor(p.x)),int(std::floor(p.y)));
    }
    const double unbounded=2000000e-19*std::pow(double(MaxTemperature)-MinTemperature,4);
    std::cout << "energy-floor ratio=" << energy/trials/unbounded << '\n';
    if(energy/trials>=unbounded*.98) return 8;
}
