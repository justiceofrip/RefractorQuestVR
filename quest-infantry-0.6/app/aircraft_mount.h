#pragma once
#include "obf2/core/math.h"

// Retail BF2's affine mount multiplication accumulates each coordinate before
// storing it as a float. Rounding intermediate products moves long rotor arms.
inline obf2::Mat4 composeAircraftMount(const obf2::Mat4& parent,const obf2::Mat4& local){
    obf2::Mat4 result=obf2::Mat4::identity();
    for(int column=0;column<4;++column){
        for(int row=0;row<3;++row){
            const double x=double(local.m[4*column])*parent.m[row];
            const double y=double(local.m[4*column+1])*parent.m[4+row];
            const double z=double(local.m[4*column+2])*parent.m[8+row];
            double value=row==2 ? (x+z)+y : column==0 ? (x+y)+z : (z+y)+x;
            if(column==3)value+=parent.m[12+row];
            result.m[4*column+row]=float(value);
        }
    }
    return result;
}
